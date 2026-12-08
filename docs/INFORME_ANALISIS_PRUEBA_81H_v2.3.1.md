# [REP-HW-001] Análisis Forense de Prueba de Estabilidad Continua (81.13 h) — Estación InBeersa v2.3.1

- **Código de Reporte:** `REP-HW-001`
- **Fecha de Análisis:** 2026-11-21
- **Ventana de Prueba Real:** 2026-11-12 13:12:39 a 2026-11-15 23:24:05 (tramo estable continuo: **81.13 horas / 3.38 días**)
- **Pilar / Capa:** Pilar 1 — Agrotech & Bio-IoT · Estación InBeersa (*Melipona eburnea* / Abejas Angelitas, Semillero Kilby UTP)
- **Firmware Auditado:** Transición `v2.3.0` → `v2.3.1` (comparado contra `v2.3.2` actual en repositorio)
- **Dataset Archivado:** `C:\Users\danie\Documents\3. AgEcoTech_I+D_y_Conservacion\04_BioSensores_Instrumentacion_y_Campo\Bio_Sensores_y_Bitacoras_Campo\InBeersa_Pruebas\2026-11-12_a_15_Prueba_Estabilidad_81h_v2.3.1\`
- **Responsable:** Daniel Felipe Duque Lizarralde

---

## 1. Veredicto Ejecutivo

> **ESTADO GENERAL: APROBADO CON HALLAZGO CRÍTICO DE CADENCIA BIOACÚSTICA (BUG DE COOLDOWN) Y MEJORAS DE CONCURRENCIA**

La estación **InBeersa v2.3.1** demostró una **estabilidad eléctrica y de firmware sobresaliente** durante **81.13 horas continuas (3.38 días)** sin un solo reinicio, brownout, corrupción de JSON ni pérdida de telemetría ambiental (**100.00% de completitud diaria**: 288/288 muestras el 13/11 y 288/288 el 14/11).

Sin embargo, el cruce forense entre los datos grabados en la MicroSD y el código C++17 reveló **1 bug lógico real de cadencia en bioacústica** (graba cada **10 min** en lugar de los **5 min** programados por una condición de borde en el cooldown), **1 vulnerabilidad de concurrencia SPI** (`mutexSPI` declarado pero nunca tomado), **15 eventos de jitter compensado de red** (+18 a +28 s) y **oportunidades claras de trazabilidad** en `data.json` y nombrado de archivos WAV.

| Dimensión Evaluada | Resultado | Cumplimiento vs Firmware |
|---|---|---|
| **Estabilidad / Uptime continuo** | **81.13 h continuas** (L20–L993), 0 reboots, 0 brownouts | **Excelente** (`WIFI_POWER_17dBm` eliminó brownouts) |
| **Integridad de `data.json`** | **993/993** líneas JSON válidas, 0 corruptas | **100%** |
| **Cadencia Biometeorológica** | Mediana **300.0 s** (935/992 intervalos exactos a 300 s); 288/288 muestras/día | **99.9%** (15 eventos de jitter compensado por red) |
| **Calidad Sensor DHT22 + VPD** | **0 valores anómalos** (`-200`/NaN); error VPD vs Tetens `<= 0.005 kPa` | **100%** |
| **Inmunización PIR y Lluvia** | PIR pasó de 97.6% falsos positivos (v2.2) a **1.71% real**; Lluvia = **0%** desde v2.3.1 | **100%** |
| **Integridad de Archivos WAV** | **500/500 WAV** (494 Normal + 6 PIR) exactos a `320,556 B` (16 kHz / 32-bit / Mono / `5.008 s`) | **100%** (0 truncados, 0 archivos de 0 B) |
| **Cadencia Bioacústica Normal** | Mediana **600.01 s (10 min)** — **490 audios** en 80.97 h (esperados: ~971) | **BUG DETECTADO** (descarta 1 de cada 2 ciclos) |

---

## 2. Reconstrucción Cronológica de la Prueba (Fases en `data.json`)

El archivo `data.json` (136,193 bytes, 993 registros NDJSON) captura en una sola línea temporal la transición de `v2.3.0` a `v2.3.1`, las pruebas de arranque y el despliegue continuo de 81 horas:

```mermaid
flowchart LR
    F1["Fase 1 (L1–L2)<br/>10/05/2026 08:54<br/>v2.3.0 sin NTP<br/>Lluvia=1 falso"] --> F2["Fase 2 (L3–L8)<br/>12/11 13:12–13:35<br/>NTP OK + v2.3.0<br/>6 Audios_PIR + IEEE-754"]
    F2 --> F3["Fase 3 (L9–L19)<br/>12/11 13:39–14:12<br/>Flash v2.3.1<br/>Pruebas arranque"]
    F3 --> F4["Fase 4 (L20–L993)<br/>12/11 14:16 → 15/11 23:24<br/>81.13 h continuas<br/>0 reboots · 490 WAV"]
```

| Fase | Líneas | Ventana Temporal | Firmware Detectado | Evidencia Forense |
|---|---|---|---|---|
| **1. Arranque previo a NTP** | `L1–L2` | `10/05/2026 08:54:31–08:55:41` | `v2.3.0` | RTC desfasado 6 meses; floats IEEE-754 largos (`24.39999962`); `Lluvia=1` por GPIO 35 flotante. |
| **2. Sincronización NTP** | `L3–L8` | `12/11/2026 13:12:39–13:35:17` | `v2.3.0` | `sincronizarRTCPorNTP()` corrigió la fecha a UTC-5; seguía `Lluvia=1` en todas las filas y `PIR_DISPARA_AUDIO=1` (generó los 6 archivos en `/Audios_PIR/`). |
| **3. Flasheo y pruebas en banco** | `L9–L19` | `12/11/2026 13:39:52–14:12:57` | `v2.3.1` | Floats limpios (`%.1f`/`%.2f`), `Lluvia=0` permanente, múltiples reinicios manuales (sesiones cortas de 1 y 3 archivos en `Audios_Normal`). |
| **4. Prueba Real Continua** | `L20–L993` | `12/11/2026 14:16:11` → `15/11/2026 23:24:05` | `v2.3.1` | **81.13 horas continuas sin un solo reinicio**, 974 registros ambientales y 490 archivos WAV consecutivos (`AudioNormal1` a `AudioNormal490`). |

---

## 3. Análisis Biometeorológico y de Sensores (`data.json`)

### 3.1 Estadísticas Globales (993 registros, 0 anomalías)

| Variable | Mínimo | Máximo | Media | Mediana | Desv. Est. ($\sigma$) | Anomalías |
|---|---|---|---|---|---|---|
| **TempI (°C)** | `22.60` | `25.50` | `23.62` | `23.50` | `0.67` | **0** |
| **HumedadI (%)** | `73.40` | `92.80` | `82.04` | `81.50` | `3.49` | **0** |
| **VPD (kPa)** | `0.21` | `0.85` | `0.53` | `0.53` | `0.11` | **0** |
| **PIR (0/1)** | `0` | `1` | — | — | — | 17 activos (`1.71%`) |
| **Lluvia (0/1)** | `0` | `1` | — | — | — | 8 activos (`0.81%`, todos en L1–L8 v2.3.0; **0 en v2.3.1**) |

### 3.2 Desglose Diario de Completitud y Microclima

| Fecha | Ventana | Muestras (Esperadas) | Completitud | TempI Media [Min–Max] | HumedadI Media [Min–Max] | VPD Media [Min–Max] | PIR=1 | Lluvia=1 |
|---|---|---:|---:|---|---|---|---|---|
| `2026-05-10` | `08:54–08:55` | 2 (pre-NTP) | — | `24.40 °C [24.4–24.4]` | `80.8% [80.6–80.9]` | `0.58 [0.58–0.59]` | 0 | 2 |
| `2026-11-12` | `13:12–23:57` | 134 (incl. pruebas) | **100%** | `23.45 °C [22.6–25.2]` | `81.5% [73.4–88.6]` | `0.54 [0.33–0.85]` | 7 | 6 |
| `2026-11-13` | `00:02–23:58` | **288 / 288** | **100.0%** | `23.28 °C [22.6–24.6]` | `83.3% [78.5–89.6]` | `0.48 [0.30–0.61]` | 9 | 0 |
| `2026-11-14` | `00:03–23:58` | **288 / 288** | **100.0%** | `24.24 °C [22.9–25.5]` | `82.9% [74.9–92.8]` | `0.52 [0.21–0.81]` | 1 | 0 |
| `2026-11-15` | `00:03–23:24` | **281 / 281** | **100.0%** | `23.40 °C [23.1–23.8]` | `80.2% [77.3–81.8]` | `0.57 [0.53–0.65]` | 0 | 0 |

### 3.3 Validación Matemática de VPD y Filtro DHT22
- **Fórmula de Tetens (`calcularVPD` en `src/sensors.cpp`):** Recalculada sobre los 993 registros con $SVP = 0.61078 \cdot \exp\left(\frac{17.27 T}{T + 237.3}\right)$ y $VPD = SVP \cdot (1 - HR/100)$. Desviación máxima = `0.0050 kPa` (media `0.0025 kPa`), coincidiendo exactamente con el redondeo `%.2f`.
- **Filtro de retención DHT22:** No apareció ninguna lectura de semilla (`25.0 °C / 75.0 %`) ni valor `-200`. Se observaron 7 rachas de 5 a 8 lecturas idénticas consecutivas (máx. 8 registros = 40 min en `L853–L860` con `23.2 °C / 81.3 %`), compatibles con inercia térmica de habitación cerrada, pero imposibles de distinguir de una retención silenciosa del filtro porque `data.json` no registra un flag `dht_ok`.

---

## 4. Auditoría de Mapeo y Constancia de Audio (Sin Análisis Acústico)

### 4.1 Integridad Estructural de Archivos WAV
- **`Audios_Normal/`:** **494 archivos `.wav`** (`151.02 MB` totales).
- **`Audios_PIR/`:** **6 archivos `.wav`** (`1.83 MB` totales), todos generados en Fase 2 (`v2.3.0`, antes de activar `PIR_DISPARA_AUDIO = 0`).
- **Integridad de cabeceras RIFF/WAVE:** **500/500 archivos (100%)** tienen tamaño exacto `320,556 bytes` (`44 B` cabecera + `320,512 B` datos PCM = `80,128` muestras @ `16,000 Hz`, `32-bit`, `1 canal Mono`, duración exacta `5.008 s`). **Cero archivos corruptos o de 0 bytes.**

### 4.2 Reconstrucción de Sesiones en `Audios_Normal/`
El nombrado `AudioNormal<contador>_<millis>.wav` permitió reconstruir **3 sesiones** exactas (evidenciando 2 reinicios iniciales durante pruebas y luego estabilidad total):

| Sesión | Archivos | Índices | Rango `millis()` | Duración | Mediana $\Delta t$ | Notas |
|---|---:|---|---|---|---|---|
| **Sesión 1** | 1 | `1` | `95.59 s` | — | — | Disparo manual web durante pruebas en banco. |
| **Sesión 2** | 3 | `1..3` | `300.16 s` – `1200.18 s` | `0.25 h` | `450.01 s` | Prueba corta previa al despliegue definitivo. |
| **Sesión 3 (Real)** | **490** | `1..490` | `300.23 s` – `291,779.73 s` | **80.97 h** | **600.01 s** | **Sesión continua sin reinicios.** 452/489 intervalos a `600 s` exactos. |

---

## 5. Fallos Identificados a Detalle (Causa Raíz en Código)

### Fallo #1 [CRÍTICO — LÓGICA]: Bug de Condición de Borde en Cooldown Bioacústico (Graba cada 10 min en vez de 5 min)
- **Síntoma en datos:** En la sesión continua de `80.97 h`, se grabaron **490 audios** (mediana `600.01 s` = 10 min) en lugar de **~971 audios** (objetivo `300 s` = 5 min).
- **Causa raíz exacta:**
  1. `src/main.cpp` (línea 39 y 191) libera `semaforoGrabacionAudio` cada `INTERVALO_AUDIO_NORMAL_MS = 300000 ms` medido desde el **inicio** del disparo.
  2. `src/audio_i2s.cpp` (línea 184–187) ejecuta la grabación de `5.008 s` y **al finalizar** actualiza `ultimoDisparoAudio = millis();` (`t_inicio + ~5,080 ms`).
  3. Cuando llega el siguiente disparo de `main.cpp` exactamente `300,000 ms` después del inicio previo, `ahora - ultimoDisparoAudio` vale `~294,920 ms < AUDIO_COOLDOWN_MS (300,000 ms)` (línea 166).
  4. **La compuerta descarta 1 de cada 2 disparos de rutina.** Curiosamente, solo cuando ocurría un jitter de red de +20 s en Core 0 el disparo llegaba a `~321 s` y lograba pasar (explicando los intervalos aislados de `321–328 s`).
- **Corrección recomendada:**
  - Registrar `ultimoDisparoAudio = ahora;` **antes** de `grabarAudioWAV()` (al inicio de la ráfaga), **y/o** reducir `AUDIO_COOLDOWN_MS` a `285000 ms` (margen de guarda de 15 s).
  - Mejor aún: aplicar `AUDIO_COOLDOWN_MS` únicamente a disparos originados por `PIR`, dejando que los disparos periódicos de `main.cpp` (que ya tienen su propio temporizador `INTERVALO_AUDIO_NORMAL_MS`) pasen sin bloqueo.

### Fallo #2 [ALTO — CONCURRENCIA]: `mutexSPI` Declarado pero Nunca Utilizado en Accesos MicroSD
- **Ubicación:** `include/globals.h:43`, `src/main.cpp:138`, `src/storage.cpp:95`, `src/audio_i2s.cpp:112`.
- **Problema:** Core 0 (`storage.cpp`) y Core 1 (`audio_i2s.cpp`) escriben en la MicroSD con la misma cadencia (`300,000 ms`) y en fase (arrancan juntos), pero **ninguno toma `mutexSPI` con `xSemaphoreTake()`**. Aunque el VFS de ESP-IDF tiene locks internos, la contención directa en bus SPI puede provocar fallos de apertura de archivo o latencias impredecibles bajo carga.
- **Corrección recomendada:**
  1. Envolver todas las operaciones `SD.open / write / flush / close` en `storage.cpp` y `audio_i2s.cpp` con `xSemaphoreTake(mutexSPI, pdMS_TO_TICKS(5000))` / `xSemaphoreGive(mutexSPI)`.
  2. Inicializar `ultimoAudioNormal` con un desfase (ej. +30 s respecto a `ultimoMuestreoMeteorologico`) para evitar que telemetría y grabación WAV compitan por SPI y corriente en el mismo segundo.

### Fallo #3 [MEDIO — TIEMPO REAL / RED]: 15 Eventos de Jitter Compensado (+18 a +28 s) y Deriva de Reloj de Muestreo
- **Síntoma en datos:** 15 intervalos entre `317 s` y `328 s` seguidos inmediatamente por un intervalo compensado de `276–293 s` (suma $\approx 604\text{--}616\text{ s}$). Además, la marca de segundos derivó `+3 min` a lo largo de 81 h (`:02` el 12/11 → `:05` el 15/11 tras ciclos de +15 s).
- **Causa raíz:** `PubSubClient::connect()` / `publicarUbidotsMQTT()` en Core 0 bloquea hasta ~25 s cuando el router o Ubidots tiene un microcorte TCP. Además, `ultimoMuestreoMeteorologico = ahora;` (línea 186 de `main.cpp`) acumula cualquier retraso de `loop()` como deriva permanente.
- **Corrección recomendada:**
  1. Configurar `mqttClient.setSocketTimeout(3);` (3 s en lugar del default de 15 s) para limitar cualquier bloqueo TCP.
  2. Desacoplar envío MQTT hacia una cola FreeRTOS (`colaTelemetria`, ¡que ya está declarada en `globals.h:44` sin usar!) o tarea de comunicaciones dedicada.
  3. Actualizar el temporizador con catch-up (`ultimoMuestreoMeteorologico += INTERVALO_MUESTREO_MS;`, con resync si el atraso supera 1 intervalo) para mantener grilla exacta sin deriva.

### Fallo #4 [MEDIO — TRAZABILIDAD]: Nombrado de WAV basado en `millis()` y Esquema JSON Incompleto
- **Problema:**
  1. Los archivos se llaman `AudioNormal490_291779734.wav` (`millis()` relativo al boot). Si la estación reinicia en campo, `contadorAudiosNormal` vuelve a `1` y puede colisionar/duplicar índices, haciendo muy difícil cruzar cada audio con la fila exacta de `data.json`.
  2. `data.json` solo serializa 8 campos (`colmena, Fecha, Hora, TempI, HumedadI, VPD, PIR, Lluvia`), descartando variables que el firmware **ya calcula**: `eventosPIRTotal` (tráfico real de abejas acumuladas por ventana), `uptimeSeg` (detectar reinicios al instante), y sin indicador `dht_ok` (para saber si actuó el filtro de retención) ni `fw` (versión de firmware).
- **Corrección recomendada:**
  1. Nombrar WAV con timestamp RTC: `/Audios_Normal/20261115_232405_N0490.wav` (con fallback a `millis()` solo si `!rtcValido`).
  2. Ampliar el JSON local en `/data.json` con `"PIR_Tot"`, `"Uptime"`, `"DHT_OK"` y `"FW"`.
  3. Re-sincronizar NTP periódicamente (ej. cada 24 h) para corregir la deriva del cristal del DS1307 (el DS1307 puede derivar $\pm 2\text{--}5\text{ s/día}$ en campo sin compensación térmica).

---

## 6. Roadmap de Mejoras para `v2.3.3` (Pre-Despliegue en Colmena Real)

| Prioridad | Cambio Técnico | Archivo(s) | Impacto Esperado |
|---|---|---|---|
| **P0** | Corregir compuerta de cooldown (marcar timestamp al inicio / aplicar solo a PIR) | `src/audio_i2s.cpp` | Restaura cadencia exacta de 5 min (`288 audios/día`). |
| **P0** | Proteger accesos MicroSD con `mutexSPI` y desfasar 30 s el timer de audio | `src/storage.cpp`, `src/audio_i2s.cpp`, `src/main.cpp` | Elimina riesgo de corrupción FAT32 por acceso concurrente Core 0/Core 1. |
| **P1** | Nombrado WAV con timestamp RTC (`YYYYMMDD_HHMMSS`) | `src/audio_i2s.cpp`, `src/sensors.cpp` | Correlación 1:1 directa entre telemetría ambiental y espectrogramas bioacústicos. |
| **P1** | Agregar `PIR_Tot`, `Uptime`, `DHT_OK`, `FW` a `/data.json` | `src/comms.cpp`, `src/main.cpp` | Auditoría completa de tráfico de piquera, reboots y salud del DHT22. |
| **P1** | Reducir timeout MQTT (`setSocketTimeout(3)`) + resincronización NTP cada 24 h | `src/comms.cpp`, `src/main.cpp` | Elimina jitters de +25 s y deriva del DS1307 en despliegues de semanas. |
| **P2** | Subcarpetas diarias en SD (`/Audios_Normal/2026-11-15/`) | `src/audio_i2s.cpp`, `src/storage.cpp` | Evita degradación $O(N)$ de apertura FAT32 en despliegues > 15 días (> 4,000 archivos). |
