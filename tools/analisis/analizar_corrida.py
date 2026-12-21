#!/usr/bin/env python3
"""Análisis de una corrida de InBeersa (data.json de la SD o exportación de Ubidots).

Aplica la REGLA COMÚN del ecosistema (cruzable con TerraBit): el hueco entre dos registros consecutivos
<= 2 h cuenta como funcionamiento; > 2 h es INTERRUPCIÓN y no cuenta. Solo biblioteca estándar.

Uso:
  python tools/analisis/analizar_corrida.py data.json
  python tools/analisis/analizar_corrida.py data.json --desde 2026-11-12 --json resumen.json --csv-diario diario.csv
  python tools/analisis/analizar_corrida.py export_ubidots.csv        # CSV con columna de tiempo (VERIFICAR con una exportación real)

Formatos de entrada:
  * NDJSON de la SD: una línea JSON por ciclo con "Fecha" (DD/MM/AAAA) y "Hora" (HH:MM:SS), hora local del RTC.
  * CSV: se busca una columna 'timestamp'/'created_at'/'datetime' (epoch s, epoch ms o ISO 8601). Las columnas
    'temperatura_interna', 'humedad_interna', 'vpd_nido', 'actividad_pir', 'lluvia_evento' se usan si existen.
"""
import argparse, csv, collections, datetime as dt, json, math, statistics as st, sys

HUECO_MAX_S = 7200          # regla común: 2 h
SALTO_CREIBLE_S = 30 * 86400
SEMILLA_T, SEMILLA_H = 25.0, 75.0   # valores iniciales del filtro DHT22 (sensors.cpp): señal de lectura fallida tras arrancar


def _ts_csv(v):
    v = v.strip()
    try:
        x = float(v)
        return dt.datetime.fromtimestamp(x / 1000 if x > 1e11 else x)
    except ValueError:
        return dt.datetime.fromisoformat(v.replace("Z", "+00:00")).replace(tzinfo=None)


def cargar(ruta):
    filas = []
    with open(ruta, encoding="utf-8", errors="replace") as f:
        primera = f.readline()
        f.seek(0)
        if primera.lstrip().startswith("{"):
            for n, l in enumerate(f, 1):
                l = l.strip()
                if not l:
                    continue
                try:
                    d = json.loads(l)
                    t = dt.datetime.strptime(d["Fecha"] + " " + d["Hora"], "%d/%m/%Y %H:%M:%S")
                except (ValueError, KeyError):
                    print(f"[AVISO] línea {n} inválida, se omite", file=sys.stderr)
                    continue
                filas.append({"t": t, "T": d.get("TempI"), "H": d.get("HumedadI"), "V": d.get("VPD"),
                              "PIR": d.get("PIR", 0), "LL": d.get("Lluvia", 0)})
        else:
            for d in csv.DictReader(f):
                col = next((c for c in d if c.lower() in ("timestamp", "created_at", "datetime")), None)
                if not col:
                    sys.exit("CSV sin columna de tiempo reconocible (timestamp/created_at/datetime)")
                num = lambda k: float(d[k]) if d.get(k) not in (None, "") else None
                filas.append({"t": _ts_csv(d[col]), "T": num("temperatura_interna"), "H": num("humedad_interna"),
                              "V": num("vpd_nido"), "PIR": num("actividad_pir") or 0, "LL": num("lluvia_evento") or 0})
    filas.sort(key=lambda r: r["t"])
    return filas


def regla_comun(filas):
    func = inter = 0
    campanas, cur = [], [filas[0]] if filas else []
    huecos = []
    for a, b in zip(filas, filas[1:]):
        g = (b["t"] - a["t"]).total_seconds()
        if g <= 0 or g > SALTO_CREIBLE_S:
            huecos.append((a["t"], b["t"], g, "hora_incoherente"))
        elif g <= HUECO_MAX_S:
            func += g
            cur.append(b)
            continue
        else:
            inter += g
            huecos.append((a["t"], b["t"], g, "interrupcion"))
        campanas.append(cur)
        cur = [b]
    if cur:
        campanas.append(cur)
    return func, inter, campanas, huecos


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("archivo")
    ap.add_argument("--desde", help="AAAA-MM-DD: descarta registros anteriores (fechas de banco/RTC mal puesto)")
    ap.add_argument("--json", help="guardar resumen en JSON")
    ap.add_argument("--csv-diario", help="guardar tabla diaria en CSV")
    a = ap.parse_args()

    filas = cargar(a.archivo)
    total = len(filas)
    if a.desde:
        corte = dt.datetime.fromisoformat(a.desde)
        descartadas = [r for r in filas if r["t"] < corte]
        filas = [r for r in filas if r["t"] >= corte]
        print(f"Descartados por --desde {a.desde}: {len(descartadas)} (p. ej. {[str(r['t']) for r in descartadas[:3]]})")
    if not filas:
        sys.exit("Sin registros")

    func, inter, campanas, huecos = regla_comun(filas)
    print(f"Registros: {len(filas)} (de {total}) | {filas[0]['t']} -> {filas[-1]['t']}")
    print(f"FUNCIONAMIENTO (regla 2 h): {func/3600:.2f} h ({int(func)} s)  |  INTERRUPCIONES > 2 h: {inter/3600:.2f} h")
    print("\nCampañas continuas (sin huecos > 2 h):")
    for c in campanas:
        d = (c[-1]["t"] - c[0]["t"]).total_seconds()
        esp = d / 300 + 1
        print(f"  {c[0]['t']} -> {c[-1]['t']}  {d/3600:7.2f} h  n={len(c):5d}  completitud~{100*len(c)/esp:6.2f}% (a 5 min)")
    print("\nHuecos:")
    for h in huecos:
        print(f"  {h[0]} -> {h[1]}  {h[2]/3600:9.2f} h  [{h[3]}]")

    cortos = [(a["t"], b["t"], int((b["t"] - a["t"]).total_seconds())) for a, b in zip(filas, filas[1:])
              if 0 < (b["t"] - a["t"]).total_seconds() < 250]
    print(f"\nIntervalos < 250 s (posibles arranques/reinicios; sin campo Uptime no se pueden confirmar): {len(cortos)}")
    for c in cortos:
        print(f"  {c[0]} -> {c[1]}  {c[2]} s")

    art = [r for r in filas if r["T"] == SEMILLA_T and r["H"] == SEMILLA_H]
    print(f"\nRegistros con exactamente T={SEMILLA_T}/HR={SEMILLA_H} (semilla del filtro DHT22 = lectura fallida): {len(art)}"
          + (f"  [{art[0]['t']} .. {art[-1]['t']}]" if art else ""))

    porDia = collections.defaultdict(list)
    for r in filas:
        porDia[r["t"].date()].append(r)
    cab = ["fecha", "n", "T_min", "T_med", "T_max", "HR_min", "HR_med", "HR_max", "VPD_med", "ventanas_PIR", "lluvia"]
    tabla = []
    for d, l in sorted(porDia.items()):
        v = [r for r in l if not (r["T"] == SEMILLA_T and r["H"] == SEMILLA_H) and r["T"] is not None]
        if not v:
            continue
        T, H = [r["T"] for r in v], [r["H"] for r in v]
        V = [r["V"] for r in v if r["V"] is not None]
        tabla.append([d.isoformat(), len(l), min(T), round(st.median(T), 2), max(T), min(H), round(st.median(H), 1), max(H),
                      round(st.mean(V), 3) if V else "", int(sum(r["PIR"] for r in l)), int(sum(r["LL"] for r in l))])
    print("\nPor día (sin artefactos 25.0/75.0):")
    print("  " + " | ".join(cab))
    for t in tabla:
        print("  " + " | ".join(str(x) for x in t))

    if a.csv_diario:
        with open(a.csv_diario, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f); w.writerow(cab); w.writerows(tabla)
    if a.json:
        resumen = {"archivo": a.archivo, "registros": len(filas), "inicio": str(filas[0]["t"]), "fin": str(filas[-1]["t"]),
                   "funcion_s": int(func), "funcion_h": round(func / 3600, 2), "interrupcion_h": round(inter / 3600, 2),
                   "campanas": [{"inicio": str(c[0]["t"]), "fin": str(c[-1]["t"]), "n": len(c),
                                 "horas": round((c[-1]["t"] - c[0]["t"]).total_seconds() / 3600, 2)} for c in campanas],
                   "regla": "hueco <= 2 h = funcionamiento; > 2 h = interrupcion"}
        with open(a.json, "w", encoding="utf-8") as f:
            json.dump(resumen, f, ensure_ascii=False, indent=2)


if __name__ == "__main__":
    main()
