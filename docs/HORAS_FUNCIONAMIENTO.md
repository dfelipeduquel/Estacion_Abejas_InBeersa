# Horas de funcionamiento de la estación InBeersa

> **GENERADO** por `tools/analisis/libro_horas.py` desde `docs/fuentes_horas.json`. No editar a mano: edita las fuentes y regenera.
> Fuente única legible por máquina: `docs/libro_horas.json`. Contrato de publicación web: `docs/CONTRATO_WEB_HORAS.md`.

**Regla común del ecosistema (cruzable con TerraBit):** hueco <= 2 h = funcionamiento; > 2 h = interrupcion (no cuenta).

## Cifras vigentes

- **Horas totales de la estación: 299.20 h** (1077115 s), del 2026-11-12T13:12:39-05:00 al 2026-12-21T16:05:12-05:00.
- **Racha continua vigente: 217.01 h** (781229 s), desde 2026-12-12T15:04:43-05:00 hasta 2026-12-21T16:05:12-05:00.
- Interrupciones (huecos > 2 h) dentro de la ventana: 639.68 h (no cuentan).
- **Con dato medido:** 243.34 h (último dato de la SD: 2026-12-19T08:13:42-05:00). **Declaradas sin dato:** 55.86 h.
- **Estado:** en marcha, **continuidad DECLARADA** hasta 2026-12-21T16:05:12-05:00 (sin datos que la respalden; ver abajo).

## Tramos continuos

| # | Inicio | Fin | Horas | Registros |
|---|---|---|---|---|
| 1 | 2026-11-12T13:12:39-05:00 | 2026-11-15T23:24:05-05:00 | 82.19 | 991 |
| 2 | 2026-12-02T01:22:40-05:00 | 2026-12-02T01:22:40-05:00 | 0.00 | 1 |
| 3 | 2026-12-12T15:04:43-05:00 | 2026-12-21T16:05:12-05:00 | 217.01 | 1936 |

## Interrupciones

| Desde | Hasta | Horas | Tipo |
|---|---|---|---|
| 2026-11-15T23:24:05-05:00 | 2026-12-02T01:22:40-05:00 | 385.98 | interrupcion |
| 2026-12-02T01:22:40-05:00 | 2026-12-12T15:04:43-05:00 | 253.70 | interrupcion |

## Fuentes consolidadas

| Id | Tipo | Archivo | Registros | SHA-256 |
|---|---|---|---|---|
| sd-2026-12-19 | sd_ndjson | `2026-12-12_a_19_Despliegue_Continuo_161h/inbeersa_data_2026-12-19.json` | 2928 | `7684f9645cc2b93e…` |

## Continuidad declarada (sin datos medidos)

Estas horas NO están respaldadas por registros: son una declaración del responsable. Se reemplazan por datos medidos al incorporar una fuente (SD o exportación de Ubidots) que cubra el intervalo.

| Desde | Hasta | Horas aportadas | Declarado por | Declarado el |
|---|---|---|---|---|
| 2026-12-19T08:13:42-05:00 | 2026-12-21T16:05:12-05:00 | 55.86 | Daniel Felipe Duque Lizarralde | 2026-12-21T16:05:12-05:00 |

> Declaracion verbal en la sesion: la estacion siguio funcionando de corrido, sin interrupciones, hasta el momento de la declaracion. Sin registros medidos que lo respalden.

Descartados: 2 registros anteriores al corte (RTC con fecha de banco).

## Semilla para el firmware (`include/config_pins.h`)

- `HORAS_FUNC_BASE_S` = **1077115**
- `HORAS_RACHA_BASE_S` = **781229**
- `HORAS_SEMILLA_EPOCH` = **1797869112** (hora local 2026-12-21T16:05:12-05:00)

Copiar a include/config_pins.h antes de flashear. Es cota inferior: si Ubidots confirma que la estacion siguio en marcha, agregar su exportacion a docs/fuentes_horas.json y regenerar para actualizar las tres constantes.

## Cómo se mantiene

1. Exportar de Ubidots (`inbeersa-nodo01`, variable `temperatura_interna`) y copiar el CSV junto a los demás datos.
2. Añadir la fuente a `docs/fuentes_horas.json` (`tipo: ubidots_csv`, `zona: utc`; el formato del CSV está por **verificar** con una exportación real).
3. `python tools/analisis/libro_horas.py --raiz-datos <carpeta>` y revisar el diff de los tres archivos generados.
4. Tras flashear v2.5.0 el firmware publica `horas_func` y `racha_continua_h`: conciliar mensualmente (diferencia esperada < 0.1 h).
