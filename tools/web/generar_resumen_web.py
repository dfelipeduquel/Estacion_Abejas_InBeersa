#!/usr/bin/env python3
"""Genera el resumen publicable de InBeersa para la web (public/data/inbeersa-summary.json de salviabiot-web) desde docs/libro_horas.json.

Por defecto SOLO escribe/imprime el JSON (no envía nada). `--enviar` hace POST a /api/telemetry-summary (KV de la web) con
Bearer TELEMETRY_SYNC_TOKEN tomado del entorno: es una acción hacia producción, usarla solo con orden de Daniel.

  python tools/web/generar_resumen_web.py                                   # imprime el JSON
  python tools/web/generar_resumen_web.py --salida <repo web>/public/data/inbeersa-summary.json
  set TELEMETRY_SYNC_TOKEN=...  &&  python tools/web/generar_resumen_web.py --enviar https://salviabiot.com
"""
import argparse, json, os, sys, urllib.request
from pathlib import Path

LIBRO = Path(__file__).resolve().parents[2] / "docs" / "libro_horas.json"


def construir(libro):
    t, r = libro["totales"], libro["racha_vigente"]
    return {
        "ambito": "academico",
        "estacion": "inbeersa",
        "horas_netas": t["funcion_h"],
        "muestras_validas": t["registros"] - t.get("lecturas_invalidas", 0),
        "campanas_activas": 1,
        "ultima_actualizacion_iso": t["corte"],
        "fuente": "libro_horas_kilby_utp (SD" + (" + continuidad declarada)" if t["declarado_s"] else ")"),
        "estado_verificacion": "DECLARADO",
        "max_gap_minutes": libro["regla"]["hueco_max_s"] // 60,
        "racha_continua_h": r["horas"],
        "racha_inicio_iso": r["inicio"],
        "horas_con_dato": t["con_dato_h"],
        "horas_declaradas": t["declarado_h"],
        "continuidad_declarada": t["declarado_s"] > 0,
        "ultimo_dato_medido_iso": t["ultimo_dato"],
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--salida", help="ruta de public/data/inbeersa-summary.json")
    ap.add_argument("--enviar", metavar="URL_BASE", help="POST a {URL_BASE}/api/telemetry-summary (requiere TELEMETRY_SYNC_TOKEN)")
    a = ap.parse_args()
    cuerpo = construir(json.loads(LIBRO.read_text(encoding="utf-8")))
    txt = json.dumps(cuerpo, ensure_ascii=False, indent=2) + "\n"
    if a.salida:
        Path(a.salida).write_text(txt, encoding="utf-8", newline="\n")
        print("escrito", a.salida)
    else:
        print(txt)
    if a.enviar:
        tok = os.environ.get("TELEMETRY_SYNC_TOKEN")
        if not tok:
            sys.exit("Falta TELEMETRY_SYNC_TOKEN en el entorno (no se imprime ni se guarda)")
        req = urllib.request.Request(a.enviar.rstrip("/") + "/api/telemetry-summary", data=txt.encode("utf-8"), method="POST",
                                     headers={"Authorization": "Bearer " + tok, "Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=20) as r:
            print("respuesta", r.status, r.read().decode("utf-8")[:200])


if __name__ == "__main__":
    main()
