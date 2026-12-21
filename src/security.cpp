/**
 * @file security.cpp
 * @brief Autenticación administrativa: AP-only, anti-CSRF, bloqueo progresivo y comparación en tiempo constante.
 */

#include "security.h"
#include "config_pins.h"
#include <WiFi.h>
#include <WebServer.h>
#include <mbedtls/base64.h>

static const char *CABECERAS_CONSERVADAS[] = {"Authorization", "Origin", "Host", "X-Requested-With"};
static const char *VALOR_CABECERA_CSRF = "InBeersa";

// Bloqueo global progresivo (el AP tiene pocos clientes; no se distingue por IP).
static const uint8_t FALLOS_ANTES_DE_BLOQUEO = 5;
static const unsigned long BLOQUEO_BASE_MS = 30000UL;   // 30 s al 5.º fallo, se duplica por fallo extra
static const unsigned long BLOQUEO_MAX_MS = 900000UL;   // tope 15 min
static uint8_t fallosConsecutivos = 0;
static unsigned long bloqueadoHasta = 0;                 // 0 = sin bloqueo

void seguridadInicializar(WebServer &servidor) {
    servidor.collectHeaders(CABECERAS_CONSERVADAS, sizeof(CABECERAS_CONSERVADAS) / sizeof(CABECERAS_CONSERVADAS[0]));
}

void seguridadCabeceras(WebServer &servidor, bool esHTML) {
    servidor.sendHeader("X-Content-Type-Options", "nosniff");
    servidor.sendHeader("X-Frame-Options", "DENY");
    servidor.sendHeader("Referrer-Policy", "no-referrer");
    servidor.sendHeader("Cache-Control", "no-store");
    if (esHTML) {
        // El dashboard usa script/estilo en línea; se prohíbe cargar o enviar nada a otros orígenes.
        servidor.sendHeader("Content-Security-Policy",
            "default-src 'none'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; "
            "connect-src 'self'; img-src 'self' data:; form-action 'self'; frame-ancestors 'none'; base-uri 'none'");
    }
}

static bool mismaSubred(const IPAddress &a, const IPAddress &b, const IPAddress &mascara) {
    return ((uint32_t)a & (uint32_t)mascara) == ((uint32_t)b & (uint32_t)mascara);
}

bool seguridadClienteEsAP(WebServer &servidor) {
    IPAddress remota = servidor.client().remoteIP();
    IPAddress ap = WiFi.softAPIP();
    IPAddress mascaraAP = WiFi.softAPSubnetMask();
    if (!mismaSubred(remota, ap, mascaraAP)) {
        return false;
    }
    // Fail-closed: si la LAN del router usa la misma subred que el AP, no se puede distinguir el origen.
    if (WiFi.status() == WL_CONNECTED && mismaSubred(WiFi.localIP(), ap, mascaraAP)) {
        Serial.println("[SEC] Subred STA coincide con la del AP: acceso administrativo denegado por ambiguedad.");
        return false;
    }
    return true;
}

// Comparación en tiempo constante (longitud incluida en el resultado).
static bool igualesTiempoConstante(const String &a, const String &b) {
    size_t n = a.length() > b.length() ? a.length() : b.length();
    uint8_t diff = (uint8_t)(a.length() != b.length());
    for (size_t i = 0; i < n; i++) {
        uint8_t ca = i < a.length() ? (uint8_t)a[i] : 0;
        uint8_t cb = i < b.length() ? (uint8_t)b[i] : 0;
        diff |= (uint8_t)(ca ^ cb);
    }
    return diff == 0;
}

static String esperadoBasicBase64() {
    String credencial = String(SECRET_OTA_USER) + ":" + String(SECRET_OTA_PASS);
    unsigned char salida[160];
    size_t escrito = 0;
    if (mbedtls_base64_encode(salida, sizeof(salida), &escrito,
                              (const unsigned char *)credencial.c_str(), credencial.length()) != 0) {
        return "";
    }
    return String((const char *)salida).substring(0, escrito);
}

static void registrarFallo() {
    fallosConsecutivos = (fallosConsecutivos < 250) ? fallosConsecutivos + 1 : fallosConsecutivos;
    if (fallosConsecutivos >= FALLOS_ANTES_DE_BLOQUEO) {
        uint8_t extra = fallosConsecutivos - FALLOS_ANTES_DE_BLOQUEO;
        unsigned long espera = BLOQUEO_BASE_MS;
        for (uint8_t i = 0; i < extra && espera < BLOQUEO_MAX_MS; i++) espera *= 2;
        if (espera > BLOQUEO_MAX_MS) espera = BLOQUEO_MAX_MS;
        bloqueadoHasta = millis() + espera;
        if (bloqueadoHasta == 0) bloqueadoHasta = 1;
        Serial.printf("[SEC] %u fallos de autenticacion: acceso administrativo bloqueado %lu s.\n",
                      fallosConsecutivos, espera / 1000UL);
    }
}

ResultadoAuth seguridadEvaluarAdmin(WebServer &servidor) {
    if (!seguridadClienteEsAP(servidor)) {
        return ResultadoAuth::FUERA_DE_AP;
    }

    // Anti-CSRF: una cabecera personalizada fuerza preflight CORS en peticiones cross-origin (que no respondemos).
    if (!servidor.hasHeader("X-Requested-With") ||
        servidor.header("X-Requested-With") != VALOR_CABECERA_CSRF) {
        return ResultadoAuth::FALTA_CABECERA;
    }
    if (servidor.hasHeader("Origin")) {
        String origen = servidor.header("Origin");
        String host = servidor.header("Host");
        if (host.length() == 0 || !(origen == "http://" + host)) {
            return ResultadoAuth::ORIGEN_INVALIDO;
        }
    }

    if (bloqueadoHasta != 0) {
        if ((int32_t)(bloqueadoHasta - millis()) > 0) {
            return ResultadoAuth::BLOQUEADO;
        }
        bloqueadoHasta = 0; // Venció el bloqueo; los fallos acumulados se conservan para el siguiente escalón
    }

    String auth = servidor.header("Authorization");
    if (auth.length() == 0) {
        return ResultadoAuth::SIN_CREDENCIALES; // Primer intento del navegador: no cuenta como fallo
    }
    String esperado = esperadoBasicBase64();
    bool ok = esperado.length() > 0 && auth.startsWith("Basic ") &&
              igualesTiempoConstante(auth.substring(6), esperado);
    if (!ok) {
        registrarFallo();
        return ResultadoAuth::CREDENCIALES_INVALIDAS;
    }
    fallosConsecutivos = 0;
    return ResultadoAuth::OK;
}

void seguridadResponderDenegado(WebServer &servidor, ResultadoAuth r) {
    seguridadCabeceras(servidor);
    switch (r) {
        case ResultadoAuth::OK:
            return;
        case ResultadoAuth::SIN_CREDENCIALES:
        case ResultadoAuth::CREDENCIALES_INVALIDAS:
            servidor.requestAuthentication(BASIC_AUTH, "InBeersa Admin");
            return;
        case ResultadoAuth::BLOQUEADO: {
            unsigned long resta = (bloqueadoHasta - millis()) / 1000UL + 1;
            servidor.sendHeader("Retry-After", String(resta));
            servidor.send(429, "application/json",
                          "{\"status\":\"error\",\"mensaje\":\"Demasiados intentos fallidos. Espere y reintente.\"}");
            return;
        }
        case ResultadoAuth::FUERA_DE_AP:
            servidor.send(403, "application/json",
                          "{\"status\":\"error\",\"mensaje\":\"Administracion solo desde la red Wi-Fi de la estacion.\"}");
            return;
        case ResultadoAuth::FALTA_CABECERA:
        case ResultadoAuth::ORIGEN_INVALIDO:
        default:
            servidor.send(403, "application/json",
                          "{\"status\":\"error\",\"mensaje\":\"Solicitud administrativa no legitima.\"}");
            return;
    }
}

bool seguridadExigirAdmin(WebServer &servidor) {
    ResultadoAuth r = seguridadEvaluarAdmin(servidor);
    if (r == ResultadoAuth::OK) return true;
    seguridadResponderDenegado(servidor, r);
    return false;
}
