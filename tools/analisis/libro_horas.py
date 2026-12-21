#!/usr/bin/env python3
"""Libro de horas de InBeersa: FUENTE ÚNICA reproducible del total de horas y de la racha continua.

Consolida TODAS las fuentes listadas en docs/fuentes_horas.json (SD y, cuando existan, exportaciones de Ubidots),
las une por marca de tiempo (sin duplicados), aplica la REGLA COMÚN del ecosistema y escribe:
  * docs/libro_horas.json               libro canónico (tramos, interrupciones, fuentes con SHA-256, semillas del firmware)
  * docs/HORAS_FUNCIONAMIENTO.md        vista legible, GENERADA (no editar a mano)
  * docs/horas_inbeersa_publico.json    subconjunto publicable para la web (contrato en docs/CONTRATO_WEB_HORAS.md)

Regla común: hueco entre registros consecutivos <= 2 h = funcionamiento; > 2 h = interrupción (no cuenta).
Racha continua = tiempo desde el último hueco > 2 h hasta el último dato.
CONTINUIDAD DECLARADA: cuando no hay datos (p. ej. la estación sigue en marcha pero no se ha bajado la SD ni exportado
Ubidots), el responsable puede DECLARAR que siguió funcionando sin interrupciones hasta una fecha (campo
`continuidad_declarada` de fuentes_horas.json). Esas horas se suman pero quedan SEPARADAS y marcadas como declaradas en
todas las salidas; se reemplazan por datos medidos en cuanto se incorpore una fuente que las cubra. Unir fuentes no altera el total mientras
todos los huecos sean <= 2 h (la suma de huecos telescopa), así que mezclar SD y Ubidots es seguro.

Uso:
  python tools/analisis/libro_horas.py --raiz-datos "<carpeta InBeersa_Pruebas>"        # recalcula y escribe
  python tools/analisis/libro_horas.py --raiz-datos "<...>" --verificar                  # no escribe; falla si el libro está desactualizado
  python tools/analisis/libro_horas.py --raiz-datos "<...>" --declarar-hasta ahora       # continuidad declarada (sin datos) hasta ahora
"""
import argparse, calendar, copy, datetime as dt, hashlib, json, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from analizar_corrida import cargar, HUECO_MAX_S, SALTO_CREIBLE_S  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
DOCS = REPO / "docs"
UTC_MENOS_5 = dt.timedelta(hours=5)  # America/Bogota, sin horario de verano; el RTC guarda hora local


def iso_local(t):
    return t.strftime("%Y-%m-%dT%H:%M:%S-05:00")


def epoch_local(t):
    """Mismo criterio que RTClib DateTime::unixtime() sobre la hora local del RTC (fecha local tratada como UTC)."""
    return calendar.timegm(t.timetuple())


def sha256(ruta):
    h = hashlib.sha256()
    with open(ruta, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def cargar_fuente(f, raiz):
    ruta = Path(raiz) / f["archivo"]
    if not ruta.is_file():
        sys.exit(f"Fuente '{f['id']}' no encontrada: {ruta}")
    filas = cargar(str(ruta))
    if f.get("zona") == "utc":  # exportaciones de Ubidots: UTC -> hora local del RTC
        for r in filas:
            r["t"] = r["t"] - UTC_MENOS_5
    return ruta, filas


def construir(cfg, raiz):
    corte_min = dt.datetime.fromisoformat(cfg["descartar_antes"])
    fuentes, union, descartados = [], {}, []
    for f in cfg["fuentes"]:
        ruta, filas = cargar_fuente(f, raiz)
        ok = [r for r in filas if r["t"] >= corte_min]
        descartados += [{"fuente": f["id"], "marca": iso_local(r["t"]), "motivo": "anterior a descartar_antes (RTC/banco)"}
                        for r in filas if r["t"] < corte_min]
        for r in ok:
            union.setdefault(r["t"], r)
        fuentes.append({"id": f["id"], "tipo": f["tipo"], "archivo": f["archivo"], "sha256": sha256(ruta),
                        "registros": len(ok), "inicio": iso_local(ok[0]["t"]) if ok else None,
                        "fin": iso_local(ok[-1]["t"]) if ok else None})
    filas = [union[k] for k in sorted(union)]
    if not filas:
        sys.exit("Sin registros")

    tramos, interrup, cur, func_total, inter_total = [], [], [filas[0]], 0, 0
    for a, b in zip(filas, filas[1:]):
        g = (b["t"] - a["t"]).total_seconds()
        if 0 < g <= HUECO_MAX_S:
            cur.append(b)
            func_total += g
            continue
        tipo = "interrupcion" if 0 < g <= SALTO_CREIBLE_S else "hora_incoherente"
        interrup.append({"desde": iso_local(a["t"]), "hasta": iso_local(b["t"]), "horas": round(g / 3600, 2), "tipo": tipo})
        if tipo == "interrupcion":
            inter_total += g
        tramos.append(cur)
        cur = [b]
    tramos.append(cur)

    def tramo(i, c):
        s = int((c[-1]["t"] - c[0]["t"]).total_seconds())
        return {"n": i, "inicio": iso_local(c[0]["t"]), "fin": iso_local(c[-1]["t"]), "funcion_s": s,
                "horas": round(s / 3600, 2), "registros": len(c)}

    lista = [tramo(i, c) for i, c in enumerate(tramos, 1)]
    ultimo = tramos[-1]
    fin_dato = ultimo[-1]["t"]

    # Continuidad declarada: solo extiende el ULTIMO tramo y solo si enlaza con el ultimo dato (hueco <= 2 h)
    declarado_s, declaraciones = 0, []
    fin_efectivo = fin_dato
    for d in cfg.get("continuidad_declarada", []):
        desde, hasta = dt.datetime.fromisoformat(d["desde"]), dt.datetime.fromisoformat(d["hasta"])
        if (desde - fin_efectivo).total_seconds() > HUECO_MAX_S:
            sys.exit(f"Declaracion no enlaza con los datos: desde={desde} pero el ultimo dato es {fin_efectivo} (hueco > 2 h). "
                     "Incorpora datos que cubran el hueco o declara desde el ultimo dato.")
        if hasta <= fin_efectivo:
            continue  # ya cubierta por datos medidos
        ext = int((hasta - fin_efectivo).total_seconds())
        declarado_s += ext
        func_total += ext
        fin_efectivo = hasta
        declaraciones.append({"desde": iso_local(desde), "hasta": iso_local(hasta), "segundos_aportados": ext,
                              "por": d.get("por", ""), "declarado_el": d.get("declarado_el", ""), "texto": d.get("texto", "")})
    if declarado_s:
        lista[-1]["fin"] = iso_local(fin_efectivo)
        lista[-1]["funcion_s"] += declarado_s
        lista[-1]["horas"] = round(lista[-1]["funcion_s"] / 3600, 2)
        lista[-1]["declarado_s"] = declarado_s
    racha_s = int((fin_efectivo - ultimo[0]["t"]).total_seconds())
    return {
        "version_esquema": 1,
        "estacion": cfg["estacion"],
        "dispositivo_ubidots": cfg["dispositivo_ubidots"],
        "zona_horaria": "America/Bogota (UTC-5, sin horario de verano); el RTC guarda hora local",
        "regla": {"hueco_max_s": HUECO_MAX_S, "texto": "hueco <= 2 h = funcionamiento; > 2 h = interrupcion (no cuenta)"},
        "fuentes": fuentes,
        "tramos": lista,
        "interrupciones": interrup,
        "continuidad_declarada": declaraciones,
        "totales": {"funcion_s": int(func_total), "funcion_h": round(func_total / 3600, 2),
                    "con_dato_s": int(func_total) - declarado_s, "con_dato_h": round((func_total - declarado_s) / 3600, 2),
                    "declarado_s": declarado_s, "declarado_h": round(declarado_s / 3600, 2),
                    "interrupcion_h": round(inter_total / 3600, 2), "registros": len(filas),
                    "lecturas_invalidas": sum(1 for r in filas if r["T"] == 25.0 and r["H"] == 75.0),
                    "primer_dato": iso_local(filas[0]["t"]), "ultimo_dato": iso_local(fin_dato),
                    "corte": iso_local(fin_efectivo)},
        "racha_vigente": {"inicio": iso_local(ultimo[0]["t"]), "fin": iso_local(fin_efectivo),
                          "segundos": racha_s, "horas": round(racha_s / 3600, 2), "declarada_s": declarado_s},
        "descartados": descartados,
        "semilla_firmware": {
            "HORAS_FUNC_BASE_S": int(func_total),
            "HORAS_RACHA_BASE_S": racha_s,
            "HORAS_SEMILLA_EPOCH": epoch_local(fin_efectivo),
            "referencia": iso_local(fin_efectivo),
            "nota": "Copiar a include/config_pins.h antes de flashear. Es cota inferior: si Ubidots confirma que la estacion siguio "
                    "en marcha, agregar su exportacion a docs/fuentes_horas.json y regenerar para actualizar las tres constantes."},
    }


def md(libro):
    t, r = libro["totales"], libro["racha_vigente"]
    L = ["# Horas de funcionamiento de la estación InBeersa",
         "",
         "> **GENERADO** por `tools/analisis/libro_horas.py` desde `docs/fuentes_horas.json`. No editar a mano: edita las fuentes y regenera.",
         "> Fuente única legible por máquina: `docs/libro_horas.json`. Contrato de publicación web: `docs/CONTRATO_WEB_HORAS.md`.",
         "",
         f"**Regla común del ecosistema (cruzable con TerraBit):** {libro['regla']['texto']}.",
         "",
         "## Cifras vigentes",
         "",
         f"- **Horas totales de la estación: {t['funcion_h']:.2f} h** ({t['funcion_s']} s), del {t['primer_dato']} al {t['corte']}.",
         f"- **Racha continua vigente: {r['horas']:.2f} h** ({r['segundos']} s), desde {r['inicio']} hasta {r['fin']}.",
         f"- Interrupciones (huecos > 2 h) dentro de la ventana: {t['interrupcion_h']:.2f} h (no cuentan).",
         f"- **Con dato medido:** {t['con_dato_h']:.2f} h (último dato de la SD: {t['ultimo_dato']}). "
         f"**Declaradas sin dato:** {t['declarado_h']:.2f} h.",
         "- **Estado:** " + ("en marcha, **continuidad DECLARADA** hasta " + t['corte'] + " (sin datos que la respalden; ver abajo)."
                             if t['declarado_s'] else "no confirmado por este libro; lo posterior vive en Ubidots / firmware."),
         "",
         "## Tramos continuos",
         "",
         "| # | Inicio | Fin | Horas | Registros |", "|---|---|---|---|---|"]
    for x in libro["tramos"]:
        L.append(f"| {x['n']} | {x['inicio']} | {x['fin']} | {x['horas']:.2f} | {x['registros']} |")
    L += ["", "## Interrupciones", "", "| Desde | Hasta | Horas | Tipo |", "|---|---|---|---|"]
    for x in libro["interrupciones"]:
        L.append(f"| {x['desde']} | {x['hasta']} | {x['horas']:.2f} | {x['tipo']} |")
    L += ["", "## Fuentes consolidadas", "", "| Id | Tipo | Archivo | Registros | SHA-256 |", "|---|---|---|---|---|"]
    for x in libro["fuentes"]:
        L.append(f"| {x['id']} | {x['tipo']} | `{x['archivo']}` | {x['registros']} | `{x['sha256'][:16]}…` |")
    if libro["continuidad_declarada"]:
        L += ["", "## Continuidad declarada (sin datos medidos)", "",
              "Estas horas NO están respaldadas por registros: son una declaración del responsable. Se reemplazan por datos medidos "
              "al incorporar una fuente (SD o exportación de Ubidots) que cubra el intervalo.", "",
              "| Desde | Hasta | Horas aportadas | Declarado por | Declarado el |", "|---|---|---|---|---|"]
        for x in libro["continuidad_declarada"]:
            L.append(f"| {x['desde']} | {x['hasta']} | {x['segundos_aportados']/3600:.2f} | {x['por']} | {x['declarado_el']} |")
        for x in libro["continuidad_declarada"]:
            if x["texto"]:
                L.append(""); L.append("> " + x["texto"])
    if libro["descartados"]:
        L += ["", f"Descartados: {len(libro['descartados'])} registros anteriores al corte (RTC con fecha de banco)."]
    s = libro["semilla_firmware"]
    L += ["", "## Semilla para el firmware (`include/config_pins.h`)", "",
          f"- `HORAS_FUNC_BASE_S` = **{s['HORAS_FUNC_BASE_S']}**",
          f"- `HORAS_RACHA_BASE_S` = **{s['HORAS_RACHA_BASE_S']}**",
          f"- `HORAS_SEMILLA_EPOCH` = **{s['HORAS_SEMILLA_EPOCH']}** (hora local {s['referencia']})",
          "", s["nota"], "",
          "## Cómo se mantiene", "",
          "1. Exportar de Ubidots (`" + libro["dispositivo_ubidots"] + "`, variable `temperatura_interna`) y copiar el CSV junto a los demás datos.",
          "2. Añadir la fuente a `docs/fuentes_horas.json` (`tipo: ubidots_csv`, `zona: utc`; el formato del CSV está por **verificar** con una exportación real).",
          "3. `python tools/analisis/libro_horas.py --raiz-datos <carpeta>` y revisar el diff de los tres archivos generados.",
          "4. Tras flashear v2.5.0 el firmware publica `horas_func` y `racha_continua_h`: conciliar mensualmente (diferencia esperada < 0.1 h)."]
    return "\n".join(L) + "\n"


def publico(libro):
    t, r = libro["totales"], libro["racha_vigente"]
    return {
        "version_esquema": 1,
        "proyecto": "InBeersa",
        "regla": libro["regla"]["texto"],
        "corte": t["corte"],
        "ultimo_dato_medido": t["ultimo_dato"],
        "horas_total": t["funcion_h"],
        "horas_total_s": t["funcion_s"],
        "horas_con_dato": t["con_dato_h"],
        "horas_declaradas": t["declarado_h"],
        "continuidad_declarada": t["declarado_s"] > 0,
        "racha_continua_h": r["horas"],
        "racha_continua_s": r["segundos"],
        "racha_inicio": r["inicio"],
        "primer_dato": t["primer_dato"],
        "validez_s": HUECO_MAX_S,
        "nota": "Cifras al corte indicado. Si continuidad_declarada es true, las horas declaradas no tienen dato medido. "
                "Si ahora - corte > validez_s y Ubidots no confirma actividad reciente, mostrar 'ultima confirmacion' y no seguir contando.",
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--raiz-datos", required=True, help="carpeta que contiene los archivos de datos (InBeersa_Pruebas)")
    ap.add_argument("--config", default=str(DOCS / "fuentes_horas.json"))
    ap.add_argument("--verificar", action="store_true", help="no escribe; sale con 1 si los archivos generados difieren")
    ap.add_argument("--declarar-hasta", metavar="ISO|ahora",
                    help="declara continuidad sin datos desde el ultimo dato medido hasta esa hora local (o 'ahora'); "
                         "actualiza fuentes_horas.json y regenera")
    ap.add_argument("--por", default="Daniel Felipe Duque Lizarralde", help="quien declara (con --declarar-hasta)")
    ap.add_argument("--texto", default="", help="nota de la declaracion (con --declarar-hasta)")
    a = ap.parse_args()

    cfg = json.loads(Path(a.config).read_text(encoding="utf-8"))
    if a.declarar_hasta:
        if a.verificar:
            sys.exit("--declarar-hasta y --verificar son excluyentes")
        ahora = (dt.datetime.now(dt.timezone.utc) - UTC_MENOS_5).replace(tzinfo=None, microsecond=0)
        hasta = ahora if a.declarar_hasta == "ahora" else dt.datetime.fromisoformat(a.declarar_hasta)
        sin = copy.deepcopy(cfg); sin["continuidad_declarada"] = []
        base = construir(sin, a.raiz_datos)
        desde = dt.datetime.fromisoformat(base["totales"]["ultimo_dato"][:19])
        if hasta <= desde:
            sys.exit(f"--declarar-hasta ({hasta}) debe ser posterior al ultimo dato medido ({desde})")
        cfg["continuidad_declarada"] = [{
            "desde": desde.isoformat(), "hasta": hasta.isoformat(), "por": a.por,
            "declarado_el": iso_local(ahora),
            "texto": a.texto or "Declaracion verbal en la sesion: la estacion siguio funcionando de corrido, sin interrupciones, "
                                "hasta el momento de la declaracion. Sin registros medidos que lo respalden."}]
        Path(a.config).write_text(json.dumps(cfg, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
        print(f"Declarada continuidad {desde} -> {hasta} (se guardo en {Path(a.config).name})")
    libro = construir(cfg, a.raiz_datos)
    salidas = {
        DOCS / "libro_horas.json": json.dumps(libro, ensure_ascii=False, indent=2) + "\n",
        DOCS / "HORAS_FUNCIONAMIENTO.md": md(libro),
        DOCS / "horas_inbeersa_publico.json": json.dumps(publico(libro), ensure_ascii=False, indent=2) + "\n",
    }
    if a.verificar:
        malos = [str(p.name) for p, c in salidas.items() if not p.is_file() or p.read_text(encoding="utf-8") != c]
        print("Libro al día." if not malos else f"Desactualizados: {malos}")
        sys.exit(1 if malos else 0)
    for p, c in salidas.items():
        p.write_text(c, encoding="utf-8", newline="\n")
        print("escrito", p.relative_to(REPO))
    t, r = libro["totales"], libro["racha_vigente"]
    print(f"TOTAL {t['funcion_h']:.2f} h | RACHA {r['horas']:.2f} h desde {r['inicio']} | ultimo dato {t['ultimo_dato']}")
    print("semilla:", libro["semilla_firmware"])


if __name__ == "__main__":
    main()
