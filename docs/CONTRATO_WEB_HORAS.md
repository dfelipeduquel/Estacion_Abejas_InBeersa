# Contrato de publicación web: horas de InBeersa

Objetivo: que `salviabiot.com` (u otra web) muestre dos cifras desde **una sola fuente de verdad**:

1. **Horas totales de la estación** (histórico acumulado, solo crece).
2. **Racha continua** (cuánto lleva funcionando sin interrupciones, y contando).

Ambas usan la **regla común del ecosistema** (cruzable con TerraBit): hueco entre ciclos consecutivos <= 2 h = funcionamiento; > 2 h = interrupción (no cuenta). La racha continua es el tiempo desde la última interrupción.

## Jerarquía de la verdad

| Nivel | Qué es | Dónde | Cuándo manda |
|---|---|---|---|
| 1 | **Cifra publicable** con su verbo y fecha | `ecosistema/ESTADO_REAL.md`, fila `KB-06` | Siempre: la web no puede afirmar más que esta fila |
| 2 | **Libro histórico** reproducible | `docs/libro_horas.json` (generado por `tools/analisis/libro_horas.py` desde `docs/fuentes_horas.json`) | Hasta el corte del libro y como semilla del firmware |
| 3 | **Dato vivo** | Ubidots `inbeersa-nodo01`: `horas_func`, `racha_continua_h`, `temperatura_interna` | Después del corte, cuando el firmware v2.5.0 ya publica |

Reportes y bitácoras (`REP-HW-018`, `INFORME_ANALISIS_PRUEBA_81H…`) **explican**, no son fuente: si discrepan con el libro, manda el libro y se corrige el reporte.

## Archivo estático publicable

`docs/horas_inbeersa_publico.json` (generado; subconjunto sin rutas ni hashes):

```json
{ "version_esquema": 1, "proyecto": "InBeersa",
  "corte": "2026-12-21T16:05:12-05:00", "ultimo_dato_medido": "2026-12-19T08:13:42-05:00",
  "horas_total": 299.2, "horas_total_s": 1077115, "horas_con_dato": 243.34, "horas_declaradas": 55.86,
  "continuidad_declarada": true,
  "racha_continua_h": 217.01, "racha_continua_s": 781229, "racha_inicio": "2026-12-12T15:04:43-05:00",
  "primer_dato": "2026-11-12T13:12:39-05:00", "validez_s": 7200 }
```

## Estado de la implementación (2026-12-21)

**Montado en el repo de la web** (`Developer\01_SalviaBIoT\salviabiot-web`, sin commit ni push): `api/inbeersa.js` + `functions/api/inbeersa.js` (`GET /api/inbeersa`), campos nuevos en `GET /api/telemetry-summary?ambito=academico`, `public/data/inbeersa-summary.json` regenerado con `tools/web/generar_resumen_web.py`, tarjeta «InBeersa» de `HorasOperacion.tsx` y pruebas en `api/__tests__/inbeersa.test.js`. La web hereda el criterio de TerraBit (`/api/estacion`) pero es código propio de InBeersa. Variables de servidor pendientes de configurar en Cloudflare Pages: `UBIDOTS_INBEERSA_TOKEN` (solo lectura) y `UBIDOTS_INBEERSA_DEVICE` (`inbeersa-nodo01`). Sin ellas la web sirve el libro congelado (`sin_confirmar`).

## Endpoint de solo lectura (Cloudflare Function en el repo de la web)

`GET /api/inbeersa-horas` → lee Ubidots con un token **de solo lectura guardado como secreto de Cloudflare** (nunca en el cliente ni en este repo) y devuelve:

```json
{ "horas_total": 299.2, "racha_continua_h": 217.01,
  "estado": "en_marcha | sin_confirmar | revisar", "continuidad": "declarada | medida",
  "ultima_confirmacion": "2026-12-21T16:05:12-05:00",
  "fuente": "ubidots | libro | libro+ubidots", "regla": "hueco <= 2 h = funcionamiento; > 2 h = interrupcion" }
```

### Algoritmo (implementado como función pura `calcularHoras` en `salviabiot-web/api/inbeersa.js`, con pruebas)

Estados posibles: **`en_marcha`** (dato reciente que confirma), **`sin_confirmar`** (valores congelados: no se sigue contando) y **`revisar`** (Ubidots contradice la continuidad declarada: se sirve el libro congelado hasta conciliar con la SD).

1. Leer de Ubidots el último valor (con timestamp) de `horas_func`, `racha_continua_h` y `temperatura_interna`. Rutas: `/api/v1.6/devices/{label}/{variable}/values/?page_size=1` (`/lv` devuelve solo el valor, sin timestamp). El formato exacto de la respuesta está por **verificar** con una llamada real.
2. **Firmware v2.5.0 publicando** (existen `horas_func` y `racha_continua_h`): manda el dato vivo. Si el último `temperatura_interna` tiene <= 2 h, `estado = en_marcha` y se suma lo transcurrido desde la última publicación horaria (tope 2 h); si no, valores congelados y `sin_confirmar`.
3. **Sin variables del firmware** (hoy): se parte del libro y se comprueba con los puntos de `temperatura_interna` posteriores al **último dato medido**:
   - Sin puntos nuevos: libro congelado, `sin_confirmar`.
   - Algún hueco > 2 h desde el último dato medido: **`revisar`** (puede ser una interrupción real o un corte de WiFi con la estación encendida; solo la SD lo resuelve).
   - Puntos continuos: `total = libro.horas_total + (último punto − corte)`, `racha` igual; `en_marcha` si el último punto tiene <= 2 h. La continuidad declarada queda así **confirmada por datos medidos** en el tramo que Ubidots cubre.
4. Invariantes: `horas_total` no decrece respecto al libro y `racha_continua_h <= horas_total`.
5. Ubidots caído o error: se sirve el libro congelado (`sin_confirmar`), nunca un error vacío ni un número inventado.

**Límite importante:** Ubidots solo tiene los ciclos que llegaron con WiFi y MQTT; la SD tiene todos. Un cálculo basado solo en Ubidots es una **cota inferior** de las horas reales: por eso un hueco en Ubidots se marca `revisar` y no se traduce solo en una interrupción.

La Function se probó localmente con el runtime real de Cloudflare (`wrangler pages dev`) **sin** credenciales de Ubidots (ruta de respaldo); la lectura contra Ubidots real y los parámetros `start`/`page_size`/`next` siguen **sin verificar**.

Cache de 60–300 s; sin datos personales; solo lectura.

## Texto sugerido (alineado con `ESTADO_REAL`: DECLARADO)

> «**299,20 h** de funcionamiento acumuladas · **217,01 h** en marcha continua (sin interrupciones mayores a 2 h). Última confirmación: 21/12/2026 16:05.»
>
> Nota visible o tooltip mientras `continuidad_declarada` sea `true`: «Incluye 55,86 h declaradas (sin registro medido) entre el 19/12 08:13 y el 21/12 16:05.» Con `estado = sin_confirmar` mostrar «Última confirmación: …» en lugar de «en marcha»; con `revisar`, «Cifra en verificación».

Decir «de la estación» y no «en colmena»: al 2026-12-10 `ESTADO_REAL` la declara fuera de colmena y no se ha verificado su ubicación actual.

## Mantenimiento

- Regenerar tras cada fuente nueva: `python tools/analisis/libro_horas.py --raiz-datos <carpeta>`; `--verificar` falla si los tres archivos generados están desactualizados.
- Actualizar la fila `KB-06` de `ESTADO_REAL.md` con la cifra nueva y la fecha.
- Conciliación mensual: `horas_func` de Ubidots vs. recálculo desde la SD (diferencia esperada < 0.1 h).
- Implementar el endpoint en el repo de la web **sin copiar código de TerraBit/SalviaBIoT_Core**: solo se replica el concepto. Este documento es el único acoplamiento entre repos.
