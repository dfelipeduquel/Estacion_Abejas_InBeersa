/**
 * @file ota.h
 * @brief Actualización de firmware OTA por HTTP sobre el AP, con firma ECDSA P-256 y rollback de imagen.
 *
 * Capas de defensa (todas obligatorias):
 *  1. Red: AP WPA2-PSK; administración solo desde la subred del AP (security.h).
 *  2. Acceso: usuario/clave + cabecera anti-CSRF + bloqueo progresivo (security.h).
 *  3. Autenticidad: el firmware viaja en un paquete `.bee` (formato abajo) con cabecera FIRMADA (ECDSA P-256).
 *     La cabecera se valida ANTES de escribir un solo byte en flash; el hash del payload se comprueba antes de
 *     confirmar la partición. La llave pública está en `ota_pubkey.h`.
 *  4. Anti-replay/downgrade: `seq` debe ser estrictamente mayor al último aceptado (guardado en NVS).
 *  5. Identidad: el paquete declara proyecto y placa; un firmware genérico o de otro proyecto se rechaza.
 *  6. Recuperación: la imagen nueva queda "pending verify" y se confirma tras `OTA_VENTANA_VALIDACION_MS`;
 *     si reinicia (o el watchdog del loop la reinicia) antes, el bootloader vuelve a la anterior.
 *  7. Datos: durante la subida se bloquean ráfagas de audio y se retiene `mutexSPI`.
 *
 * Formato del paquete `.bee` v1 (enteros big-endian; generado por tools/ota_tool.py):
 *   off  tam  campo
 *     0    4  magic "BEE1"
 *     4    2  formato (=1)
 *     6    2  reservado (=0)
 *     8   16  proyecto  ASCII relleno con NUL (= OTA_PROYECTO_ID)
 *    24   16  placa     ASCII relleno con NUL (= OTA_PLACA_ID)
 *    40   16  versión   ASCII relleno con NUL (p. ej. "2.4.1")
 *    56    4  seq       (estrictamente creciente)
 *    60    4  tamaño del payload (bytes)
 *    64   32  SHA-256 del payload
 *    96   64  firma ECDSA-P256 r||s sobre SHA-256(bytes 0..95)
 *   160    N  payload = firmware.bin
 */

#ifndef OTA_H
#define OTA_H

#include <Arduino.h>

// Identidad del paquete (tools/ota_tool.py lee estos valores de aquí: fuente única de verdad)
#define OTA_PROYECTO_ID "InBeersa"
#define OTA_PLACA_ID    "esp32dev"
#define OTA_EXTENSION   ".bee"

class WebServer;

// Ventana de salud (ms desde el arranque) tras la cual la imagen se marca válida.
// OJO: un reinicio manual/corte de energía dentro de esta ventana tras un OTA hace rollback a la versión previa.
#define OTA_VENTANA_VALIDACION_MS 30000UL

/** Registra `POST /api/ota`, `POST /api/auth` (comprobar credenciales) y `GET /api/info`. */
void otaRegistrarRutas(WebServer &servidor);

/** Reinicio diferido post-OTA y confirmación de imagen. Llamar en cada vuelta de loop. */
void otaProcesar();

/** true mientras hay una actualización en curso (el audio no debe iniciar ráfagas). */
bool otaEnCurso();

/** Segundos funcionales acumulados (NVS persistente + sesión actual en tiempo real). */
uint64_t obtenerSegundosFuncionales();

/** Número de arranques registrados en NVS. */
uint32_t obtenerConteoArranques();

/** Persiste en NVS los segundos funcionales acumulados de la sesión actual (usar antes de reiniciar). */
void guardarHorasFuncionalesAhora();

#endif // OTA_H
