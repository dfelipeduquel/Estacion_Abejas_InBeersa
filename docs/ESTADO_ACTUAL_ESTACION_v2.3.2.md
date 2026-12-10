# Estado Final de la Estación InBeersa — Cierre de Fase de Validación (`v2.3.2`)

- **Proyecto:** Estación Agrometeorológica y Bioacústica InBeersa (*Melipona eburnea* / Abejas Angelitas)
- **Responsable:** Daniel Felipe Duque Lizarralde — Semillero Kilby (UTP) / Ecosistema SalviaBIoT
- **Fecha de Corte:** 2026-12-09
- **Firmware Vigente en Repositorio:** `v2.3.2` (Plataforma `ESP32` · C++17 · FreeRTOS · PlatformIO)
- **Última Prueba Validada:** Prueba continua de **81.13 horas (3.38 días)** (`2026-11-12` a `2026-11-15`) bajo `v2.3.1`
- **Veredicto de Cierre de Fase:** **ESTABLE EN HARDWARE Y TELEMETRÍA · LISTA PARA SPRINT `v2.3.3` (FIXES DE SOFTWARE PRE-CAMPO)**

---

## 1. Semáforo Consolidado por Subsistema

| Subsistema | Estado | Evidencia en Prueba Real (81.13 h) | Acción Pendiente (`v2.3.3`) |
|---|---|---|---|
| **Alimentación & Uptime** | **VERDE** | **81.13 h continuas**, `0` reinicios, `0` brownouts (`WIFI_POWER_17dBm` validado). | Mantener configuración actual. |
| **Sensado DHT22 + VPD** | **VERDE** | `993/993` lecturas válidas, `0` errores `-200`/NaN; error VPD vs Tetens `<= 0.005 kPa`. | Agregar bandera `DHT_OK` al JSON para distinguir retención del filtro de estabilidad real. |
| **Detección PIR (GPIO 27)** | **VERDE** | Falsos positivos erradicados (`97.6%` en v2.2 → `1.71%` real en v2.3.1). | Exponer `PIR_Tot` (`eventosPIRTotal`) en `/data.json`. |
| **Sensor de Lluvia (GPIO 35)** | **VERDE** *(Deshabilitado)* | `0%` falsos positivos en `v2.3.1` (`HABILITAR_LLUVIA = 0`). | Habilitar solo cuando se conecte módulo físico con pull-up externo `10 kΩ` a `3.3 V`. |
| **RTC DS1307 + Auto-NTP** | **VERDE** | Sincronización automática NTP UTC-5 verificada (`10/05/2026` → `12/11/2026`). | Añadir resincronización NTP periódica cada `24 h` para compensar deriva del DS1307. |
| **Almacenamiento MicroSD + LittleFS** | **AMARILLO** | `993/993` JSON íntegros y `500/500` WAV conformes (`320,556 B`), `0` archivos truncados. | **P0:** Proteger accesos `SD.*` con `mutexSPI` (creado pero no usado) y desfasar 30 s el timer de audio; **P2:** subcarpetas diarias `YYYY-MM-DD/`. |
| **Bioacústica I2S (INMP441)** | **AMARILLO** | Integridad PCM perfecta (`16 kHz / 32-bit / Mono / 5.008 s`), pero cadencia real de **10 min** (490 WAV en 80.97 h) en vez de **5 min**. | **P0:** Corregir condición de borde en cooldown de `src/audio_i2s.cpp`; **P1:** nombrar WAV con timestamp RTC (`YYYYMMDD_HHMMSS`). |
| **Wi-Fi + MQTT Ubidots** | **AMARILLO** | Operación estable; 15 eventos de jitter compensado (`+18` a `+28 s`) por bloqueos TCP de `PubSubClient`. | **P1:** `mqttClient.setSocketTimeout(3)` + catch-up del temporizador de muestreo en `src/main.cpp`. |

---

## 2. Resumen de Validación de la Prueba de 81.13 h

- **Completitud biometeorológica:** `288/288` muestras el 13/11 (`100%`), `288/288` el 14/11 (`100%`) y `281/281` el 15/11 hasta desconexión (`100%`).
- **Rango medido (prueba en habitación):** `TempI` `22.6–25.5 °C` ($\mu = 23.62 \pm 0.67\,^\circ\text{C}$), `HumedadI` `73.4–92.8%` ($\mu = 82.04 \pm 3.49\%$), `VPD` `0.21–0.85 kPa` ($\mu = 0.53 \pm 0.11\,\text{kPa}$).
- **Consumo de almacenamiento en MicroSD:** `~153 MB` en 3.38 días (`151.02 MB` en 494 WAV Normal + `1.83 MB` en 6 WAV PIR + `136 KB` en `data.json`). Corregido el bug de cooldown a 5 min exactos, el consumo proyectado en campo será de **~90 MB/día** (`~2.7 GB/mes`, viable para MicroSD de 16–32 GB por varios meses).

---

## 3. Backlog Cerrado para Sprint `v2.3.3` (Pre-Despliegue en Colmena Real)

1. **[P0] Fix de Cooldown Bioacústico (`src/audio_i2s.cpp`):** Registrar `ultimoDisparoAudio = ahora` al *inicio* de la ráfaga y/o aplicar `AUDIO_COOLDOWN_MS` únicamente a disparos PIR para que la rutina de `main.cpp` grabe cada 5 min exactos (`288 audios/día`).
2. **[P0] Protección de Concurrencia SPI (`src/storage.cpp`, `src/audio_i2s.cpp`, `src/main.cpp`):** Adquirir/liberar `mutexSPI` en todas las operaciones `SD.*` y desfasar `ultimoAudioNormal` 30 s respecto a `ultimoMuestreoMeteorologico`.
3. **[P1] Trazabilidad de WAV con Timestamp RTC (`src/audio_i2s.cpp`, `src/sensors.cpp`):** Cambiar de `AudioNormal<N>_<millis>.wav` a `YYYYMMDD_HHMMSS_N<NNNN>.wav` (con fallback a `millis()` solo si `!rtcValido`).
4. **[P1] Enriquecimiento de `/data.json` (`src/comms.cpp`, `src/main.cpp`):** Incluir `"PIR_Tot"`, `"Uptime"`, `"DHT_OK"` y `"FW"` en el JSON local.
5. **[P1] Reducción de Jitter y Deriva (`src/comms.cpp`, `src/main.cpp`):** Configurar `mqttClient.setSocketTimeout(3)`, temporizador con catch-up controlado (`+= INTERVALO_MUESTREO_MS`) y resincronización NTP automática cada 24 h.
6. **[P2] Subcarpetas Diarias en MicroSD (`src/audio_i2s.cpp`, `src/storage.cpp`):** Guardar audios en `/Audios_Normal/YYYY-MM-DD/` para evitar degradación $O(N)$ en FAT32 en despliegues > 15 días.

---

## 4. Trazabilidad y Ubicación de Activos de Esta Fase

- **Informe Técnico Detallado (en repo):** `docs/INFORME_ANALISIS_PRUEBA_81H_v2.3.1.md`
- **Reporte Maestro SalviaBIoT (`REP-HW-001`):** Archivo interno `REP-HW-001_Analisis_Prueba_Estabilidad_81h_InBeersa_v2.3.1.md` (fuera del repositorio).
- **Dataset Crudo Archivado (153 MB):** Archivo local `2026-11-12_a_15_Prueba_Estabilidad_81h_v2.3.1/` (fuera del repositorio; disponible bajo solicitud).
- **Historial de Versiones:** `docs/CHANGELOG.md`
