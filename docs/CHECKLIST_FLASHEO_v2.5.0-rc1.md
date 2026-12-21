# Lista de verificación — v2.5.0-rc1 (horas de funcionamiento + Ubidots)

Estado: **candidata (rc), construida y compilada, NO probada en placa.** Todo lo marcado «verificar» está sin confirmar.

## A. Antes de flashear (en el PC)

- [ ] `pio run -e esp32dev` termina en SUCCESS (referencia: RAM 49 764 B, Flash 1 019 617 B).
- [ ] Pruebas nativas en verde: `g++ -std=gnu++17 -Wall -Wextra -Iinclude tools/pruebas/test_horas_func.cpp src/horas_func.cpp -o test_horas && ./test_horas` → «0 fallos».
- [ ] **Semilla:** regenerar el libro (`python tools/analisis/libro_horas.py --raiz-datos <carpeta>`). Si Ubidots confirma que la estación siguió en marcha después del 2026-12-19 08:13:42, exportar el CSV, añadirlo a `docs/fuentes_horas.json` y regenerar; copiar las **tres** constantes (`HORAS_FUNC_BASE_S`, `HORAS_RACHA_BASE_S`, `HORAS_SEMILLA_EPOCH`) a `include/config_pins.h` y recompilar. Con la semilla actual (corte 19/12) el primer ciclo contará el hueco hasta el flasheo como **interrupción** (> 2 h) y la racha arrancará en 0. **Verificar.**
- [ ] `include/secrets.h` (no se lee aquí) define `SECRET_UBIDOTS_DEVICE = "inbeersa-nodo01"` y `SECRET_OTA_PASS` distinto de la clave del AP (hoy compila con la advertencia de que no está definido). **Verificar.**
- [ ] Decidir cómo se flashea (ver sección D).

## B. Primera hora tras flashear (monitor serie 115200 + Ubidots)

- [ ] Arranque: línea `[HORAS] Sin registro valido ... Semilla = N s` (primera vez) o `[HORAS] Regla comun: ...` (si ya había registro).
- [ ] `[NTP] ... RTC sincronizado` aparece al conectar el WiFi (sin esto, el RTC puede no ser confiable tras un arranque).
- [ ] Cada 5 min: `[HORAS] ciclo #N resultado=... | funcion=X h`. Resultado `1` = funcionamiento, `0` = primer ciclo.
- [ ] En el **ciclo 1** el log de `[UBIDOTS]` dice «con horas» y el JSON incluye `horas_func`, `racha_continua_h`, `ciclos_total`, `reinicios_falla`.
- [ ] `racha_continua_h` coherente con lo esperado: continúa la racha si el hueco contra la semilla es <= 2 h; empieza en ~0 si fue mayor.
- [ ] En Ubidots, dispositivo **`inbeersa-nodo01`**, aparecen las 3 variables nuevas en la primera hora, y las 5 originales siguen llegando cada 5 min.
- [ ] `horas_func` ≈ semilla (± minutos) y coherente con el último `HorasFunc` de la SD.
- [ ] `/api/telemetria` devuelve `horasFuncRegla`, `horasInterrup`, `rachaContinuaH`, `ciclosTotal`, `reiniciosFalla`, `antiguedadDatoS` (≤ 300 s); el dashboard muestra «Funcionamiento … h · dato hace … s».
- [ ] La SD tiene `/horas.dat` de 48 bytes y `/data.json` conserva el mismo formato de siempre.

## C. Seguimiento

| Cuándo | Qué mirar | Esperado |
|---|---|---|
| **+1 h** | Segunda tanda de extras (ciclo 13) | `horas_func` sube ≈ 1.00 h; `ciclos_total` ≈ 13; sin duplicados raros en Ubidots |
| **Medianoche** | Que nada se reinicie ni se corte el flujo | Sin reinicios (`reinicios_falla` igual); `horas_func` sigue creciendo ~1 h por hora; el cambio de fecha en el RTC no afecta al contador |
| **+24 h** | Balance del día | `horas_func` ≈ semilla + 24 h (± 0.1 h); `horas_interrup` = 0 si no hubo cortes > 2 h; ~24 puntos de `horas_func` en Ubidots (~288 de las variables base ×5) |
| **Prueba de corte** (opcional, supervisada) | Desenchufar 1 min y reconectar | `horas_func` no baja; la pérdida es ≤ 1 ciclo; un corte > 2 h aparece en `horas_interrup`, no en `horas_func` |

Señales de alarma: `[HORAS] ALERTA: no se pudo persistir`, `resultado=3`/`4` repetido (hora corrupta), `reinicios_falla` creciendo sin causa, `horas_func` que retrocede.

## D. Preparación del flasheo final (pendiente de Daniel; todo **verificar**)

Esto responde a lo de «OTA, bits y demás» para la estación definitiva. Este repo trae lo necesario, pero hay decisiones tuyas:

1. **Primer flasheo por USB, no por OTA:** el OTA firmado exige que la estación ya tenga una versión con OTA y la llave pública. La estación final debería recibir bootloader + tabla de particiones + firmware por cable la primera vez. La tabla de particiones es la predeterminada de `esp32dev` (dos slots OTA de 1 310 720 B; `platformio.ini` no define otra). **Verificar** en la placa con `GET /api/info` (`slot`, `libreSlotBytes`).
2. **Llaves OTA:** `tools/ota_tool.py keygen` genera el par; la pública va en `include/ota_pubkey.h` (hoy en plantilla = OTA bloqueada «fail-closed») y la privada **fuera del repo**. Sin esto, la OTA no funciona. `ota_tool.py secretos` genera las credenciales OTA en `secrets.h` y `ota_tool.py chequeo` hace la revisión previa sin imprimir secretos; `ota_tool.py estado` lee `/api/info` de la estación ya flasheada. **Verificar.**
3. **`erase-flash` o no:** borrar toda la flash elimina NVS (contadores, `seq` anti-replay de OTA). Con esta versión el contador se recupera desde `/horas.dat` de la SD y de la semilla, pero `seq` vuelve a 0. Prefiere no borrar si no hace falta.
4. **Token de Ubidots:** va compilado; la v2.4.0 ya avisa que MQTT va por 1883 sin TLS (token en claro). Rotar el token y pasar a 8883 sigue en hoja de ruta.
5. **Rollback OTA:** una imagen nueva se confirma tras 30 s de loop sano; un corte de luz en esos 30 s revierte a la versión anterior (comportamiento de v2.4.0).
6. **Subir el `seq` y la versión** en cada paquete `.bee`; `2.5.0-rc1` cabe en el campo de versión (máx. 15 caracteres).

Nada de lo anterior se ha ejecutado: no se flasheó, no se hizo commit ni push.
