/**
 * @file security.h
 * @brief Control de acceso administrativo de la estación (AP-only, anti-CSRF, anti-fuerza-bruta, cabeceras seguras).
 *
 * Modelo de amenazas (resumen):
 *  - El AP es WPA2-PSK: protege el aire frente a terceros, pero todo el que conozca la clave del AP puede
 *    capturar tráfico de otros clientes. Por eso el firmware OTA además va FIRMADO (ver ota.h): la clave del
 *    panel por sí sola nunca basta para instalar código.
 *  - Las acciones administrativas solo se aceptan desde la subred del AP, nunca desde la LAN del router.
 *  - Las acciones destructivas exigen cabecera personalizada (bloquea CSRF cross-origin) y credenciales.
 */

#ifndef SECURITY_H
#define SECURITY_H

#include <Arduino.h>

class WebServer;

enum class ResultadoAuth : uint8_t {
    OK = 0,
    FUERA_DE_AP,
    FALTA_CABECERA,
    ORIGEN_INVALIDO,
    BLOQUEADO,
    SIN_CREDENCIALES,
    CREDENCIALES_INVALIDAS
};

/** Registra las cabeceras HTTP que el servidor debe conservar (Authorization, Origin, Host, X-Requested-With). */
void seguridadInicializar(WebServer &servidor);

/** Añade cabeceras de endurecimiento (nosniff, anti-clickjacking, no-store). Llamar antes de `send()`. */
void seguridadCabeceras(WebServer &servidor, bool esHTML = false);

/** true si el cliente de la petición actual pertenece a la subred del SoftAP (y no es ambiguo con la LAN STA). */
bool seguridadClienteEsAP(WebServer &servidor);

/** Evalúa los requisitos administrativos SIN responder (cuenta fallos de credenciales). */
ResultadoAuth seguridadEvaluarAdmin(WebServer &servidor);

/** Envía la respuesta HTTP (401/403/429) correspondiente a un resultado distinto de OK. */
void seguridadResponderDenegado(WebServer &servidor, ResultadoAuth r);

/** Evalúa y, si se deniega, responde. @return true solo si el cliente puede ejecutar la acción. */
bool seguridadExigirAdmin(WebServer &servidor);

#endif // SECURITY_H
