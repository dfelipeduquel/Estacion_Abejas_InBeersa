# OTA segura por el AP — InBeersa `v2.4.0` (paquetes `.bee`)

Estado: **CONSTRUIDO** (compila; empaquetado y rechazos verificados en Python con una llave temporal). **No probado en hardware.**

## Qué es un `.bee`
Un solo archivo: **cabecera firmada de 160 B + firmware**. Declara proyecto (`InBeersa`), placa (`esp32dev`), versión, `seq` y el hash
del firmware, todo firmado con tu llave privada. La estación valida la cabecera **antes de escribir un solo byte en flash**; un `.bin`
genérico, de otro proyecto o sin firma no entra. PlatformIO sigue generando `firmware.bin`; `ota_tool.py empaquetar` lo convierte
(y se niega si el binario no trae la marca `BEEFW:` de esta estación). La extensión `.bee` es solo identidad: la seguridad está en la firma.

## Capas

| Capa | Mecanismo | Qué detiene |
|---|---|---|
| Red | AP **WPA2-PSK**, máx. 3 clientes | Curiosos, redes clonadas |
| Alcance | Administración **solo desde la subred del AP** | Ataques desde la LAN/Internet |
| Acceso | Usuario/clave (tiempo constante) + bloqueo progresivo (5 fallos → 30 s … 15 min) | Fuerza bruta |
| Anti-CSRF / navegador | `X-Requested-With` + `Origin`; CSP, `X-Frame-Options`, `nosniff` | Páginas maliciosas, clickjacking |
| **Autenticidad** | Cabecera `.bee` firmada ECDSA P-256 + hash del payload | Quien robe la clave del Wi-Fi/panel **no puede** instalar su código |
| Identidad | Proyecto + placa dentro de la parte firmada | Firmware genérico o de otro proyecto |
| Anti-replay | `seq` estrictamente creciente (NVS) | Reinstalar una versión vieja firmada |
| Recuperación | Rollback si no se confirma en 30 s **+ watchdog de loop (60 s)** | Firmware roto o colgado |
| Datos | Audio bloqueado + `mutexSPI` durante la subida | WAV/FAT corruptos |

Límites honestos: con WPA2-PSK quien conozca la clave del AP puede ver el tráfico HTTP de otros clientes (la firma es lo que protege el firmware).
**Secure Boot y Flash Encryption NO están activados** (son irreversibles): quien tenga la placa en la mano sigue teniendo control total.

## Por qué los secretos van en `include/secrets.h`
Las claves del AP y del panel deben estar **dentro del firmware** (la estación las compara) y **fuera de Git**. `secrets.h` es el único
archivo que cumple ambas cosas: se compila en el binario y `.gitignore` lo excluye. La llave **privada** de firma es lo opuesto: nunca
entra al firmware ni al repo; vive en `~/.inbeersa/` cifrada con su passphrase.

| Secreto | Dónde vive | Para qué |
|---|---|---|
| `SECRET_AP_PASS` | `secrets.h` (compilada) | Entrar al Wi-Fi de la estación (WPA2) |
| `SECRET_OTA_USER` / `SECRET_OTA_PASS` | `secrets.h` (compilada) | Panel: reiniciar, purgar SD, subir `.bee` |
| Llave privada de firma + passphrase | `~/.inbeersa/` + su gestor de contraseñas | Firmar `.bee` (solo en su PC) |

## Primera vez (en orden)

1. `python tools/ota_tool.py secretos` — añade y muestra **una vez** `SECRET_OTA_USER`/`SECRET_OTA_PASS` aleatorios (no toca lo que ya exista).
   Revise la clave del AP: `SECRET_AP_PASS` debe tener 12–63 caracteres (`--sugerir-ap` propone una).
2. `pip install cryptography` y `python tools/ota_tool.py keygen` — crea la llave privada cifrada y escribe `include/ota_pubkey.h`. Respalde la llave y su passphrase fuera de línea.
3. `python tools/ota_tool.py chequeo` — debe terminar en «Listo para continuar» (el aviso de «estación no responde» es normal aquí).
4. `pio run -e esp32dev -t upload` — **único flasheo por cable**.
5. Conectar el PC al Wi-Fi de la estación y `python tools/ota_tool.py estado` → `firmaOtaConfigurada True`.

## Actualizar (cada versión)

```powershell
pio run -e esp32dev
python tools/ota_tool.py subir
```
Las credenciales del panel se leen de `secrets.h` (o de `INBEERSA_OTA_USER`/`INBEERSA_OTA_PASS` si existen); la passphrase de la llave se pide por prompt.
Desde el celular: `python tools/ota_tool.py empaquetar` genera `.pio/build/esp32dev/InBeersa-<ver>.bee`; llévelo al celular y súbalo en el dashboard (`http://192.168.4.1/`).
Para revisar un paquete sin subirlo: `python tools/ota_tool.py verificar <archivo.bee>`.

## Recuperación y rotación
- Rollback automático si la imagen nueva se reinicia o cuelga antes de 30 s (un reinicio manual o corte de energía dentro de esa ventana también lo dispara).
- Si AP y OTA quedan inaccesibles: cable (GPIO0 a GND + pulso EN).
- **Rotar la llave** sin cable: genere la nueva (`keygen --forzar` tras respaldar la vieja), compile (la pública nueva queda en el firmware) y **firme ese paquete con la llave VIEJA**; desde ahí firme con la nueva. Si pierde la llave y no rotó, solo se recupera por cable.
- `seq` es la hora UNIX del PC: si firma con el reloj del PC adelantado, la estación rechazará paquetes legítimos posteriores; mantenga el reloj en hora. Restablecer `seq` exige cable.

## Pruebas pendientes en hardware
Paquete válido OK · payload alterado (403) · `seq` repetido (409) · otro proyecto (403) · 6 claves erróneas (429) · acceso desde la LAN del router (403) ·
POST sin `X-Requested-With` (403) · rollback con un build que se reinicia · watchdog con un build que se cuelga · subida durante una ráfaga de audio · verificación `mbedtls` con una firma real.
