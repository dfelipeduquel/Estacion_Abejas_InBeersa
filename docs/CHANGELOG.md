# Bitácora Técnica de Ingeniería: Firmware InBeersa C++17

**Proyecto:** Estación Agrometeorológica y Bioacústica InBeersa (*Melipona eburnea* / Abejas Angelitas)  
**Semillero:** Kilby (Universidad Tecnológica de Pereira)  
**Autor & Líder Técnico:** Daniel Felipe Duque Lizarralde  

---

## [v2.5.0-rc1] - 2026-12-17 (Horas de funcionamiento por regla común + publicación a Ubidots) — CONSTRUIDO, sin probar en hardware

- **Regla común del ecosistema (cruzable con TerraBit):** hueco entre ciclos consecutivos <= 2 h = funcionamiento; > 2 h = interrupción (se suma aparte, no cuenta). Lógica pura en `src/horas_func.cpp` / `include/horas_func.h` (sin hardware).
- **Contador histórico por uptime (`ota.cpp`) intacto:** sigue alimentando `HorasFunc` del JSON de la SD y `horasFunc` de la web. La regla común es un contador NUEVO e independiente.
- **Ubidots (solo se AÑADE):** `horas_func` (2 decimales), `ciclos_total` y `reinicios_falla`, una vez cada 12 ciclos (ciclos 1, 13, 25…; ~1 h). Si el MQTT está caído ese ciclo, quedan pendientes y salen en cuanto haya enlace. Las 5 variables originales siguen cada ciclo y sin cambios. Buffer de payload 256 → 384 B (el de PubSubClient ya era 512) con comprobación de truncamiento.
- **Persistencia (`src/horas_persist.cpp`):** registro de 40 B con magic, versión y CRC-32 en NVS (dos ranuras A/B alternas) y en `/horas.dat` de la SD. Se escribe en CADA ciclo (antes: cada 15 min). Al arrancar se concilia, campo a campo, el valor más avanzado entre los candidatos válidos (todos los campos son monótonos). Pérdida máxima ante corte: <= 1 ciclo (~5 min) frente a ~15 min.
- **`reinicios_falla`:** cuenta arranques por `PANIC`, `INT_WDT`, `TASK_WDT`, `WDT` y `BROWNOUT` (`esp_reset_reason()`); se persiste de inmediato en el arranque.
- **Hora:** dentro de una sesión el hueco se mide con `millis()` (inmune a saltos de NTP/RTC); tras un arranque, con la hora del RTC. Un RTC ajustado a la hora de compilación (estaba detenido) no es confiable hasta el primer NTP (`obtenerEpochRTC()`). Hora que retrocede o salto > 30 d: no suma a nada y se re-ancla.
- **Semilla:** `max(HORAS_FUNC_BASE_S, contador por uptime en NVS)` solo si no hay ningún registro válido; además `HORAS_FUNC_BASE_S` actúa como cota inferior (reflashear con un valor mayor de la SD corrige la historia). **Verificar** el valor final contra el último `HorasFunc` de la SD antes del flasheo.
- **Web local:** `/api/telemetria` añade `horasFuncRegla`, `horasInterrup`, `ciclosTotal`, `reiniciosFalla` y `antiguedadDatoS` (-1 sin datos); el dashboard muestra horas y antigüedad del dato. Lo que ya mostraba no cambia.
- **Pruebas nativas:** `tools/pruebas/test_horas_func.cpp` (regla de 2 h, hora mala, CRC con bit-flip en los 40 B, conciliación, cadencia 1/12, simulación de corte de 3 h). Se ejecutan con g++ (ver el encabezado del archivo): 677 comprobaciones, 0 fallos.
- **Versión:** `FIRMWARE_VERSION` 2.4.0 → 2.5.0-rc1 (compatible con el formato `.bee`: máx. 15 caracteres).
- **Tamaño:** RAM 49 708 → 49 764 B (+56 B, 15.2 %); Flash 1 014 493 → 1 019 617 B (+5 124 B, 77.4 % → 77.8 % del slot de 1 310 720 B). Medido con `pio run -e esp32dev`.
- **Racha continua (añadido 2026-12-21):** `EstadoHoras.rachaS` = segundos desde la última interrupción (hueco > 2 h); se reinicia ante una interrupción o una hora increíble y se concilia desde el registro más avanzado (no por máximo). Se publica como **`racha_continua_h`** junto a `horas_func`, `ciclos_total` y `reinicios_falla` (cada 12 ciclos) y se expone en `/api/telemetria` (`rachaContinuaH`) y en el dashboard. Registro persistido v2 (48 B); el v1 nunca llegó a una placa.
- **Semilla con marca de tiempo:** `HORAS_FUNC_BASE_S`, `HORAS_RACHA_BASE_S` y `HORAS_SEMILLA_EPOCH` (config_pins.h) salen de `docs/libro_horas.json`. El primer ciclo mide el hueco contra la marca: <= 2 h continúa la racha; > 2 h la reinicia y suma la interrupción.
- **Fuente única:** `tools/analisis/libro_horas.py` consolida las fuentes de `docs/fuentes_horas.json` (SD, luego Ubidots) y genera `docs/libro_horas.json`, `docs/HORAS_FUNCIONAMIENTO.md` y `docs/horas_inbeersa_publico.json`. Contrato web: `docs/CONTRATO_WEB_HORAS.md`.
- **Continuidad declarada (2026-12-21):** el libro admite `continuidad_declarada` (horas sin dato medido, declaradas por el responsable) siempre SEPARADAS y marcadas. Semilla vigente: 1 077 115 s totales (299.20 h = 243.34 medidas + 55.86 declaradas), racha 781 229 s (217.01 h), referencia 2026-12-21 16:05:12. Refrescar con `libro_horas.py --declarar-hasta ahora`.
- **Web (2026-12-21):** montada en `salviabiot-web` (sin commit): `GET /api/inbeersa`, resumen con racha y desglose medido/declarado y tarjeta en `/estado`. Aquí solo queda `tools/web/generar_resumen_web.py`, que genera `inbeersa-summary.json` desde el libro (y, con `--enviar` y orden de Daniel, lo publica al KV). Estados `en_marcha` / `sin_confirmar` / `revisar`.
- **Pruebas:** 813 comprobaciones, 0 fallos (incluye racha, conciliación y semilla con marca). **Tamaño:** RAM 49 772 B, Flash 1 020 121 B (77.8 %).
- **No verificado en placa:** todo el comportamiento en hardware (ver `docs/CHECKLIST_FLASHEO_v2.5.0-rc1.md`).

---

## [v2.4.0] - 2026-12-12 (OTA firmada por el AP + endurecimiento de seguridad) — CONSTRUIDO, sin probar en hardware

- **OTA (`src/ota.cpp`, `include/ota.h`):** `POST /api/ota` solo por el AP; paquete **`.bee`** de un solo archivo con cabecera **firmada ECDSA P-256** (proyecto, placa, versión, `seq`, hash; validada antes de escribir en flash), llave pública en `include/ota_pubkey.h` (*fail-closed* si es plantilla), anti-replay por `seq` en NVS, `GET /api/info`, `POST /api/auth`.
- **Rollback:** `verifyRollbackLater()` devuelve `true`; la imagen se confirma tras 30 s de loop sano (`esp_ota_mark_app_valid_cancel_rollback`). **Watchdog de `loop()` de 60 s** (`WDT_LOOP_TIMEOUT_S`) para que un cuelgue también dispare el rollback.
- **Seguridad (`src/security.cpp`, `include/security.h`):** administración solo desde la subred del AP, Basic en tiempo constante, bloqueo progresivo, anti-CSRF (cabecera + `Origin`), CSP/`X-Frame-Options`/`nosniff`/`no-store`.
- **AP:** WPA2-PSK, máx. 3 clientes, comprobación en compilación de longitud de clave (8–63) y aviso < 12; se eliminó la clave del AP del dashboard **y del puerto serie**.
- **Superficie web:** `/api/limpiar-sd` y `/api/reiniciar` ahora `POST` + admin; `/api/test-audio` y `/api/sync-ntp` solo `POST`.
- **Retirado:** ArduinoOTA/espota (puerto 3232, autenticación MD5 débil, requiere firewall): menos superficie y menos flash.
- **Tooling:** `tools/ota_tool.py` (`keygen`, `empaquetar`, `verificar`, `subir`), `tools/README_OTA.md`, `SECRET_OTA_*` en `secrets.h.example`.
- **Pendiente conocido:** MQTT a Ubidots va por `1883` sin TLS (el token viaja en claro por Internet) — hoja de ruta: TLS `8883` y rotar el token.
- **Tamaño:** `firmware.bin` 988 389 B → 1 011 733 B (77.2 % del slot de 1 310 720 B).

---

## [v2.3.3] - 2026-12-09 (Sprint Pre-Campo: Concurrencia SPI, Trazabilidad WAV y Anti-Deriva)

### Cambios Implementados
- **[P0] Protección Total de Concurrencia SPI (`src/storage.cpp`, `src/comms.cpp`):** Extendida la protección con `mutexSPI` a todas las operaciones `SD.*` restantes (`asegurarEstructuraCarpetasSD`, `limpiarRegistrosSD`, `obtenerUltimosRegistrosJSON` y `/descargar-datos`).
- **[P1] Nombrado de WAV con Timestamp RTC (`src/audio_i2s.cpp`, `src/sensors.cpp`, `include/sensors.h`):** Añadido `obtenerTimestampRTCArchivo()` para nombrar los archivos como `YYYYMMDD_HHMMSS_N<NNNN>.wav` (o `_P<NNNN>.wav` en disparos PIR), con fallback automático a `millis()` solo si `!rtcValido`.
- **[P1] Enriquecimiento de `/data.json` (`src/comms.cpp`, `src/main.cpp`, `include/globals.h`):** Agregados los campos `"PIR_Tot"`, `"Uptime"`, `"DHT_OK"` y `"FW"` al JSON local sin romper compatibilidad con el Dashboard Web ni Ubidots.
- **[P1] Reducción de Jitter MQTT y Deriva Temporal (`src/comms.cpp`, `src/main.cpp`):** Configurado `mqttClient.setSocketTimeout(3)`, temporizadores con catch-up controlado (`+= INTERVALO_MUESTREO_MS` con guarda anti-saltos) y resincronización NTP automática cada 24 h cuando hay enlace Wi-Fi STA.
- **[P2] Subcarpetas Diarias en MicroSD (`src/audio_i2s.cpp`):** Almacenamiento de audios en `/Audios_Normal/YYYY-MM-DD/` (y `/Audios_PIR/YYYY-MM-DD/`) creando la carpeta diaria bajo `mutexSPI` para evitar degradación $O(N)$ de FAT32.

---

## [v2.0.0] - Migración Integral de MicroPython a C++17 Modular

### 1. Motivación y Diagnóstico del Código Legacy (MicroPython)
- **Fallo Crítico en ISR de PIR:** En `Interrupciones.py`, la detección de movimiento en la piquera invocaba operaciones I/O de audio I2S y montaje de tarjeta SD por 5 segundos dentro de la interrupción. Esto provocaba pánicos del kernel (*Interrupt WDT timeout*).
- **Lectura Falsa de MQ-135:** El sensor de gases estaba mapeado como pin digital `Pin.IN` en GPIO 34 en lugar de lectura analógica por ADC, anulando el sensado de calidad de aire en la colmena.
- **Bloqueos `utime.sleep()`:** Esperas síncronas bloqueaban el microcontrolador ante caídas de la red WiFi o pérdida de sincronismo con el broker HiveMQ.
- **Mapeo Eléctrico Desactualizado:** Se detectaron incongruencias entre los pines declarados en el script y las conexiones reales de la placa PCB medidas en laboratorio.

---

### 2. Mapeo de Acciones y Cambios Realizados

| Módulo Legacy (MicroPython) | Archivo C++17 Modular | Justificación y Mejora Técnica |
|---|---|---|
| *Configuraciones dispersas* | `include/config_pins.h` | Centralización unificada de pines según la hoja de continuidad de laboratorio de la PCB InBeersa. |
| *Variables globales mutables* | `include/globals.h` | Estructuras formales (`TelemetriaInBeersa`), tipos estrictos y primitivas FreeRTOS (semáforos y colas). |
| *Leds con `Pin.on()` dispersos* | `include/hmi.h` & `src/hmi.cpp` | Abstracción de LEDs de diagnóstico con manejo formal de la lógica inversa nativa de la placa. |
| `Funciones.py` (DHT & MQ-135) | `include/sensors.h` & `src/sensors.cpp` | Lectura de DHT22 interior/exterior protegida contra `NaN`, lectura analógica del MQ-135 con promedio de 8 muestras y filtro de media móvil exponencial (EMA, $\alpha=0.2$). |
| `Interrupciones.py` | `src/sensors.cpp` (ISRs) | Interrupciones de hardware ultraligeras (`IRAM_ATTR`), con debounce por software no bloqueante y sincronización con semáforos binarios FreeRTOS (`xSemaphoreGiveFromISR`). |
| `Funciones.py` (`FuncionAudio`) | `include/audio_i2s.h` & `src/audio_i2s.cpp` | Migración de audio I2S a **DMA por hardware** usando `driver/i2s.h` de ESP-IDF, ejecutado en una tarea dedicada anclada al Core 1 de FreeRTOS. Escritura de cabeceras WAV estándar de 32-bit PCM. |
| `sdcard.py` & montaje manual | `include/storage.h` & `src/storage.cpp` | Manejo del bus SPI para MicroSD con fallback transparente a **LittleFS** en caso de que la tarjeta falle o sea retirada en campo. |
| `Funciones.py` (WiFi & MQTT) | `include/comms.h` & `src/comms.cpp` | Conexión WiFi asíncrona, reconexión automática sin congelar el muestreo y serialización ultra rápida con `ArduinoJson`. |
| `main.py` | `src/main.cpp` | Orquestación en arquitectura basada en eventos, cero `delay()` en bucle principal, temporizadores no bloqueantes `millis()` y soporte para telemetría continua y ráfagas bioacústicas. |

---

## [v2.3.0] - Estabilización Post-Prueba 22h: Desacoplo de Pines, Cooldown Bioacústico, Filtro DHT y Auto-NTP

### 1. Diagnóstico Forense (Prueba de 22 Horas Continua)
- **Cruce de Pines SPI vs PIR:** En v2.2 `PIN_PIR_MOVIMIENTO` compartía `GPIO 14` con el reloj SPI `PIN_SD_SCK`. A 4 MHz, cada ciclo de escritura disparaba la interrupción `isrPIR` en bucle continuo generando 6,809 grabaciones de audio WAV innecesarias (2.18 GB).
- **Cruce de Pines I2S INMP441:** El micrófono digital presentaba pines invertidos en cabecera (`SD=27`, `WS=33`) y colisión con `PIN_LED_SD_MAL=32`.
- **Anomalías en Bus 1-Wire DHT22:** Se registraron 5 muestras atípicas (-200.0°C) por timeout de respuesta en 3,211 lecturas (99.84% confiabilidad).
- **Desfase Temporal del RTC DS1307:** Deriva horaria acumulativa por falta de auto-sincronización atómica.

---

### 2. Correcciones Implementadas en Silicio y Firmware

| Módulo / Archivo | Cambio Realizado | Justificación de Ingeniería |
|---|---|---|
| `include/config_pins.h` | `PIN_PIR_MOVIMIENTO = 27` | Desacopla la interrupción del PIR del reloj SPI SCK (GPIO 14), erradicando los falsos positivos por diafonía y actividad de bus. |
| `include/config_pins.h` | `PIN_I2S_SCK = 18`<br/>`PIN_I2S_WS = 32`<br/>`PIN_I2S_SD = 26` | Conciliación definitiva con el ruteo físico de la PCB InBeersa (J4) para captura PCM 32-bit @ 16 kHz. |
| `include/config_pins.h` | `PIN_LED_SD_MAL = 33` | Reubicación preventiva del LED de fallo MicroSD para liberar GPIO 32 al reloj Word Select (WS) de audio. |
| `include/config_pins.h` | `#define AUDIO_COOLDOWN_MS 300000` | Definición de constante de enfriamiento (5 min = 300 s) para la compuerta temporal bioacústica. |
| `src/audio_i2s.cpp` | Compuerta temporal en `tareaProcesamientoAudio` | Implementación de dead-time no bloqueante de 5 minutos mediante `millis()`. Descarta disparos repetitivos del PIR durante ventanas activas sin bloquear el Core 1. |
| `src/sensors.cpp` | Filtro de retención en `leerDHTInterno` y `leerDHTExterno` | Si el sensor retorna `NaN`, `-200.0°C` o valores fuera de rango físico, se retiene el último valor válido (con semilla segura $25^\circ\text{C}$ / $75\%$), protegiendo el cálculo de VPD y `/data.json`. |
| `src/comms.cpp` | Sincronización automática NTP $\to$ RTC | Al registrarse el flanco de conexión WiFi STA, se invoca inmediatamente `sincronizarRTCPorNTP()` hacia `pool.ntp.org` / `time.google.com` (UTC-5 Colombia). |
| `include/config_pins.h` | `DEFAULT_WIFI_POWER = WIFI_POWER_17dBm` | Atenuación suave de potencia RF WiFi (~50 mW) para suprimir picos transitorios de 500 mA y prevenir brownout durante escrituras MicroSD. |
| `src/main.cpp` | `INTERVALO_MUESTREO_MS = 300000` | Sincronización del ciclo biometeorológico a 5 minutos (288 muestras/día), alineando telemetría ambiental, Ubidots y rutina bioacústica. |
| `src/comms.cpp` | Dashboard Web Temático & Acciones de Élite | Interfaz embebida en memoria Flash con paleta oro miel/carbón, SoftAP concurrente (`192.168.4.1`), mDNS `http://inbeersa.local`, streaming de `/descargar-datos`, prueba de audio I2S, purga segura de MicroSD y tabla viva de historial. |
| `src/storage.cpp` | `limpiarRegistrosSD()` y `obtenerUltimosRegistrosJSON()` | Rutinas de lectura segura de cola de registros JSON y reinicialización de almacenamiento. |
| `src/main.cpp` | Bump a v2.3.0 y actualización de banners | Sincronización de versiones de telemetría y diagnóstico por consola UART. |

---

## [v2.3.1] - Desacoplo de Disparo PIR, Bypass de Audio Manual Web y Formateo Decimal

### 1. Diagnóstico del Comportamiento en Caliente (Prueba en Vivo)
- **Monopolio del Semáforo de Audio por el PIR:** Cada detección de movimiento en piquera (`isrPIR`) liberaba el semáforo `semaforoGrabacionAudio`. Tras vencer el cooldown de 5 minutos, el PIR ganaba inmediatamente la ventana y registraba ráfagas `/Audios_PIR/`, bloqueando los audios periódicos de rutina y saturando el log con advertencias de enfriamiento.
- **Bloqueo del Botón de Audio en Dashboard Web:** Cuando el usuario pulsaba "Grabar Audio WAV", la tarea de audio lo rechazaba si el cooldown seguía activo por un pulso previo del PIR.
- **Falsos Positivos de Lluvia en Interior:** GPIO 35 es un pin de sólo entrada (*Input Only*) en el ESP32 y carece de resistencias pull-up/pull-down internas en silicio. Al no haber sensor conectado a J8, la línea quedaba flotando y disparaba la interrupción `isrLluvia` por ruido electromagnético.
- **Representación Numérica IEEE-754:** Los valores de telemetría se serializaban con colas binarias flotantes (`24.70000076`), afectando la presentación en el frontend y ocupando espacio innecesario en la MicroSD.

---

### 2. Mejoras de Ingeniería Aplicadas

| Módulo / Archivo | Cambio Realizado | Justificación Técnica |
|---|---|---|
| `include/config_pins.h` | `PIR_DISPARA_AUDIO = 0` | Desacopla la ISR del PIR de la tarea de audio. El PIR audita el tráfico de abejas (`contadorPIRAcumulado`) con total precisión, mientras que las ráfagas bioacústicas de rutina corren en cadencia limpia y periódica de 5 minutos. |
| `include/config_pins.h` | `HABILITAR_LLUVIA = 0` | Desactiva temporalmente el sensado de lluvia para evitar interrupciones por alta impedancia en GPIO 35 mientras no esté conectado el módulo físico. |
| `src/audio_i2s.cpp` | Bypass de Cooldown para Audio Manual | La bandera `banderaAudioManualWeb` permite que las peticiones del botón web graben inmediatamente en caliente sin esperar los 300 segundos del temporizador. |
| `src/sensors.cpp` | `INPUT_PULLDOWN` en GPIO 27 (PIR) | Inmunización eléctrica contra ruido parásito en la entrada del sensor PIR. |
| `src/comms.cpp` | Formateo Fijo `%.1f` / `%.2f` en JSON | `snprintf` directo para serializar telemetría limpia (`"TempI": 24.7`, `"VPD": 0.66`) en `/data.json` y Ubidots. |
| `src/comms.cpp` | Formateo con `toFixed()` en Tabla Web | Renderizado visual nítido de variables biofísicas en el Dashboard Web sin artefactos flotantes. |
| `src/comms.cpp` | Ruta `/favicon.ico` con HTTP 204 | Supresión de logs `[WebServer] request handler not found` en consola. |

---

## [v2.3.2] - Preparación para Repositorio Público, Externalización de Secretos y Estructura Estándar

### Cambios Realizados
| Módulo / Archivo | Cambio Realizado | Justificación |
|---|---|---|
| `include/secrets.h.example`<br/>`include/secrets.h` (`.gitignore`) | Externalización de credenciales Wi-Fi, SoftAP y token Ubidots | Evita exposición de claves privadas y tokens en el repositorio público, manteniendo compilación limpia mediante `__has_include`. |
| `include/config_pins.h`<br/>`src/main.cpp`<br/>`src/comms.cpp` | Macro unificada `FIRMWARE_VERSION` y desacoplo de textos de red fijos | Sincronización de versiones entre banners seriales y footer del Dashboard Web; logs agnósticos al SSID configurado. |
| `platformio.ini` | Definición de `default_envs = esp32dev` y entorno `[env:calibracion]` | Permite compilar tanto el firmware principal como la utilidad de calibración sin editar manualmente `platformio.ini`. |
| Estructura del Repositorio | Consolidación en `docs/` y `tools/calibracion/` | Eliminación de archivos obsoletos (`boot.py`), duplicados en raíz (`CHANGELOG_INGENIERIA.md`) y rutas locales absolutas (`*.code-workspace`). |
| `README.md` | Documentación técnica principal | Guía sobria de arquitectura, pinout, configuración de credenciales y despliegue PlatformIO. |



