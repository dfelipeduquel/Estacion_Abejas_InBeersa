# AGENTS.md — Estacion_InBeersa (Semillero Kilby UTP)

> Contrato técnico compartido para cualquier agente de código (Claude, Gemini, Codex, Cursor, Copilot).

## 1. Rol y Alcance
- **Proyecto:** Firmware de la estación bioacústica y bioclimática **InBeersa** (conservación de abejas angelitas, Semillero Kilby UTP — independiente de IP corporativa de SalviaBIoT).
- **MCU y Toolchain:** `esp32dev` · PlatformIO + Arduino Framework · C++17 (`-std=gnu++17`) · `monitor_speed = 115200`.
- **Entornos en `platformio.ini`:** `esp32dev` (producción) y `calibracion` (`tools/calibracion/calibracion_sensores.cpp`).

## 2. Pinout y Hardware Verificado (`include/config_pins.h` · v2.3.2)
| Subsistema | Pines GPIO | Notas críticas |
| :--- | :--- | :--- |
| **DHT22 Interno / Externo** | `GPIO 2` (J5) / `GPIO 23` (J6) | Banderas `HABILITAR_DHT_INTERNO=1`, `HABILITAR_DHT_EXTERNO=0` |
| **MQ135 / Sensor Lluvia** | `GPIO 34` (J3 ADC1_CH6) / `GPIO 35` (J8) | **GPIO 34: uso real DESCONOCIDO** (MQ135 vs. lluvia analógica); no asumirlo. `GPIO 35` sin pull-up interno; `HABILITAR_MQ135=0`, `HABILITAR_LLUVIA=0` |
| **PIR Piquera** | `GPIO 27` (J1) | Reubicado de 14 para no colisionar con SCK SPI |
| **Audio I2S (`INMP441`)** | `SCK=18`, `WS=32`, `SD=26` | 16 kHz, ráfagas 5s, cooldown 5 min (`AUDIO_COOLDOWN_MS`) |
| **RTC `DS1307` (I2C `0x68`)** | `SDA=5`, `SCL=4` | — |
| **MicroSD (SPI)** | Primario: `SCK=14, MOSI=13, MISO=16, CS=17` | Contingencia: `SCK=12, MOSI=17, MISO=16, CS=13` |
| **LEDs HMI (LOW = ON)** | `21` (Alive), `19` (RTC), `22` (DHTI), `25` (DHTE), `33` (SD) | Lógica inversa |

## 3. Reglas Específicas y Seguridad
- **Compilación:** Validar entornos afectados con `pio run -e esp32dev` / `pio run -e calibracion`.
- **Energía WiFi:** Mantener `DEFAULT_WIFI_POWER = WIFI_POWER_17dBm` para evitar *brownout* al escribir en MicroSD.
- **Credenciales:** Nunca leer ni commitear `include/secrets.h`; actualizar `include/secrets.h.example` si se añaden claves.

## Cifras y estados
- Antes de escribir cualquier dato, cifra o estado de este proyecto, verifícalo en la fuente de verdad del autor (no pública) y usa el verbo exacto: VALIDADO, CONSTRUIDO, EN DESARROLLO, HOJA DE RUTA o DECLARADO.
- Si no tienes acceso a esa fuente, pregunta; no lo afirmes.

## Reportes y trazabilidad
- Este repo es del ámbito `academico`. Todo reporte de sesión, auditoría o decisión se escribe **fuera de este repo**, en el hub de su ámbito. No elijas ruta ni ID a mano: desde esta carpeta ejecuta `python ../../00_Ecosistema_HQ/herramientas/nuevo_reporte.py --titulo "<título>"` (ajusta la ruta relativa hasta `Developer/00_Ecosistema_HQ`; el script elige hub y prefijo, calcula el ID libre entre todos los hubs y crea el archivo con *front-matter* válido; `--dry-run` simula sin crear nada), rellena el cuerpo y ejecuta `python herramientas/cerrar.py` en `00_Ecosistema_HQ`. Si el ámbito es ambiguo, pregunta una vez. Sin commit ni push salvo orden de Daniel.
- Sin acceso al disco de Daniel: entrega el reporte completo en tu respuesta con su *front-matter* y di que debe guardarse en el hub de su ámbito.
- La documentación técnica propia del repo (README, ARCHITECTURE, `docs/`) sí se queda aquí.
