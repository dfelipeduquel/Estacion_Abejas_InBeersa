/**
 * @file ota.cpp
 * @brief OTA por HTTP (POST /api/ota) con paquete `.bee` firmado (ECDSA P-256), anti-replay y rollback de imagen.
 *
 * El formato `.bee` está documentado en ota.h y se genera con tools/ota_tool.py.
 * La cabecera (160 B) se valida por completo —incluida la firma— antes de escribir en flash.
 */

#include "ota.h"
#include "security.h"
#include "ota_pubkey.h"
#include "config_pins.h"
#include "globals.h"
#include "hmi.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ecp.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/bignum.h>

// =============================================================================
// ROLLBACK: el core marca la app válida en initArduino() salvo que esta función devuelva true.
// Símbolo débil con enlace C en esp32-hal-misc.c -> requiere extern "C".
// =============================================================================
extern "C" bool verifyRollbackLater() {
    return true;
}

// Marca de identidad dentro del binario: ota_tool.py la lee para empaquetar la versión correcta y para
// negarse a empaquetar un binario que no sea de esta estación. Se referencia en /api/info para que el linker la conserve.
static const char MARCA_FW[] = "BEEFW:" FIRMWARE_VERSION;

static const uint32_t TIMEOUT_ESPERA_AUDIO_MS = 8000; // Ráfaga WAV (5 s) + margen de escritura SD
static const char *NVS_ESPACIO = "ota";
static const char *NVS_CLAVE_SEQ = "seq";

// Contador persistente de horas funcionales (fuente de verdad en NVS)
static const char *NVS_ESPACIO_STATS = "inbeersa";
static const char *NVS_CLAVE_FUNC_S = "func_s";
static const char *NVS_CLAVE_BOOTS = "boots";
static const unsigned long INTERVALO_FLUSH_FUNC_MS = 900000UL; // 15 min para cuidar ciclos de flash NVS

static uint64_t funcSegBaseRam = 0;
static uint32_t conteoArranques = 0;
static unsigned long ultimoFlushFuncMs = 0;
static bool statsInicializado = false;

// Formato .bee v1
static const size_t BEE_TAM_FIRMADO = 96;     // bytes 0..95 cubiertos por la firma
static const size_t BEE_TAM_CABECERA = 160;   // 96 + 64 (firma)
static const uint16_t BEE_FORMATO = 1;

static WebServer *srv = nullptr;
static volatile bool otaActivo = false;
static bool mutexRetenido = false;
static bool imagenValidada = false;
static unsigned long reinicioProgramadoMs = 0; // 0 = sin reinicio pendiente

// Estado de la subida HTTP en curso
static ResultadoAuth subidaAuth = ResultadoAuth::SIN_CREDENCIALES;
static String subidaError = "";
static int subidaCodigoError = 500;
static uint8_t cabecera[BEE_TAM_CABECERA];
static size_t cabeceraLlena = 0;
static bool payloadIniciado = false;
static uint32_t payloadEsperado = 0;
static uint32_t payloadRecibido = 0;
static uint32_t subidaSeq = 0;
static char subidaVersion[17] = {0};
static uint8_t shaEsperado[32];
static mbedtls_sha256_context ctxSha;
static bool ctxShaActivo = false;

bool otaEnCurso() {
    return otaActivo;
}

// =============================================================================
// UTILIDADES
// =============================================================================
static uint32_t secuenciaAceptada() {
    Preferences p;
    p.begin(NVS_ESPACIO, true);
    uint32_t s = p.getULong(NVS_CLAVE_SEQ, 0);
    p.end();
    return s;
}

static void guardarSecuencia(uint32_t s) {
    Preferences p;
    if (p.begin(NVS_ESPACIO, false)) {
        p.putULong(NVS_CLAVE_SEQ, s);
        p.end();
    }
}

static void inicializarContadorFuncional() {
    if (statsInicializado) return;
    Preferences p;
    if (p.begin(NVS_ESPACIO_STATS, false)) {
        if (!p.isKey(NVS_CLAVE_FUNC_S)) {
            funcSegBaseRam = (uint64_t)HORAS_FUNC_BASE_S;
            p.putULong64(NVS_CLAVE_FUNC_S, funcSegBaseRam);
        } else {
            funcSegBaseRam = p.getULong64(NVS_CLAVE_FUNC_S, (uint64_t)HORAS_FUNC_BASE_S);
        }
        conteoArranques = p.getULong(NVS_CLAVE_BOOTS, 0) + 1;
        p.putULong(NVS_CLAVE_BOOTS, conteoArranques);
        p.end();
    } else {
        funcSegBaseRam = (uint64_t)HORAS_FUNC_BASE_S;
        conteoArranques = 1;
    }
    ultimoFlushFuncMs = millis();
    statsInicializado = true;
    Serial.printf("[NVS] Fuente de verdad: %.2f h funcionales (%llu s) | Arranque #%u\n",
                  (double)funcSegBaseRam / 3600.0, (unsigned long long)funcSegBaseRam, conteoArranques);
}

void guardarHorasFuncionalesAhora() {
    if (!statsInicializado) return;
    unsigned long ahora = millis();
    uint32_t deltaS = (ahora - ultimoFlushFuncMs) / 1000UL;
    if (deltaS == 0) return;
    funcSegBaseRam += deltaS;
    ultimoFlushFuncMs += (unsigned long)deltaS * 1000UL;
    Preferences p;
    if (p.begin(NVS_ESPACIO_STATS, false)) {
        p.putULong64(NVS_CLAVE_FUNC_S, funcSegBaseRam);
        p.end();
    }
}

uint64_t obtenerSegundosFuncionales() {
    if (!statsInicializado) return (uint64_t)HORAS_FUNC_BASE_S;
    return funcSegBaseRam + ((millis() - ultimoFlushFuncMs) / 1000UL);
}

uint32_t obtenerConteoArranques() {
    return conteoArranques;
}

static uint32_t leerU32BE(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

/** Compara un campo ASCII de 16 bytes relleno con NUL contra una cadena esperada. */
static bool campo16Igual(const uint8_t *campo, const char *esperado) {
    uint8_t ref[16] = {0};
    size_t n = strlen(esperado);
    if (n > 16) return false;
    memcpy(ref, esperado, n);
    return memcmp(campo, ref, 16) == 0;
}

/** Verifica ECDSA P-256 (r||s crudo) sobre un resumen SHA-256 ya calculado. */
static bool verificarFirma(const uint8_t msg[32], const uint8_t sig[64]) {
    mbedtls_ecp_group grp;
    mbedtls_ecp_point Q;
    mbedtls_mpi r, s;
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&Q);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);

    bool ok = false;
    if (mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
        mbedtls_ecp_point_read_binary(&grp, &Q, OTA_PUBKEY, sizeof(OTA_PUBKEY)) == 0 &&
        mbedtls_ecp_check_pubkey(&grp, &Q) == 0 &&
        mbedtls_mpi_read_binary(&r, sig, 32) == 0 &&
        mbedtls_mpi_read_binary(&s, sig + 32, 32) == 0) {
        ok = (mbedtls_ecdsa_verify(&grp, msg, 32, &Q, &r, &s) == 0);
    }

    mbedtls_mpi_free(&s);
    mbedtls_mpi_free(&r);
    mbedtls_ecp_point_free(&Q);
    mbedtls_ecp_group_free(&grp);
    return ok;
}

// =============================================================================
// PREPARACIÓN / LIBERACIÓN DEL SISTEMA PARA ESCRIBIR FLASH
// =============================================================================
static bool prepararSistema() {
    otaActivo = true; // Bloquea nuevas ráfagas de audio de inmediato
    if (mutexSPI != nullptr && !mutexRetenido) {
        // Esperar a que termine una ráfaga WAV en curso para no truncar el archivo ni corromper FAT.
        if (xSemaphoreTake(mutexSPI, pdMS_TO_TICKS(TIMEOUT_ESPERA_AUDIO_MS)) != pdTRUE) {
            otaActivo = false;
            return false;
        }
        mutexRetenido = true;
    }
    return true;
}

static void liberarSistema() {
    if (ctxShaActivo) {
        mbedtls_sha256_free(&ctxSha);
        ctxShaActivo = false;
    }
    if (mutexRetenido && mutexSPI != nullptr) {
        xSemaphoreGive(mutexSPI);
        mutexRetenido = false;
    }
    otaActivo = false;
}

static void fallarSubida(int codigo, const String &mensaje) {
    subidaCodigoError = codigo;
    subidaError = mensaje;
}

/** Valida la cabecera .bee completa (identidad, secuencia, tamaño y firma) y abre la partición de destino. */
static bool iniciarDesdeCabecera() {
    if (memcmp(cabecera, "BEE1", 4) != 0) {
        fallarSubida(400, "El archivo no es un paquete .bee valido");
        return false;
    }
    uint16_t formato = ((uint16_t)cabecera[4] << 8) | cabecera[5];
    if (formato != BEE_FORMATO) {
        fallarSubida(400, "Version de formato .bee no soportada");
        return false;
    }
    if (!campo16Igual(cabecera + 8, OTA_PROYECTO_ID) || !campo16Igual(cabecera + 24, OTA_PLACA_ID)) {
        fallarSubida(403, "Paquete de otro proyecto o placa: rechazado");
        return false;
    }
    memcpy(subidaVersion, cabecera + 40, 16);
    subidaVersion[16] = '\0';
    subidaSeq = leerU32BE(cabecera + 56);
    payloadEsperado = leerU32BE(cabecera + 60);
    memcpy(shaEsperado, cabecera + 64, 32);

    if (payloadEsperado < 4096 || payloadEsperado > ESP.getFreeSketchSpace()) {
        fallarSubida(413, "Tamano de firmware fuera de rango para la particion OTA");
        return false;
    }
    if (subidaSeq <= secuenciaAceptada()) {
        fallarSubida(409, "Secuencia no mayor a la ultima aceptada (replay/downgrade rechazado)");
        return false;
    }

    // Firma sobre SHA-256 de los primeros 96 bytes: cubre proyecto, placa, versión, seq, tamaño y hash del payload.
    uint8_t msg[32];
    if (mbedtls_sha256_ret(cabecera, BEE_TAM_FIRMADO, msg, 0) != 0 ||
        !verificarFirma(msg, cabecera + BEE_TAM_FIRMADO)) {
        fallarSubida(403, "Firma del paquete INVALIDA: rechazado sin escribir en flash");
        Serial.println("[OTA][SEC] Firma de cabecera invalida. Nada escrito en flash.");
        return false;
    }

    if (!prepararSistema()) {
        fallarSubida(503, "Sistema ocupado (grabacion de audio en curso); reintente");
        return false;
    }
    mbedtls_sha256_init(&ctxSha);
    ctxShaActivo = true;
    if (mbedtls_sha256_starts_ret(&ctxSha, 0) != 0) {
        fallarSubida(500, "Error iniciando SHA-256");
        liberarSistema();
        return false;
    }
    if (!Update.begin(payloadEsperado, U_FLASH)) {
        fallarSubida(500, String("Update.begin: ") + Update.errorString());
        liberarSistema();
        return false;
    }
    payloadIniciado = true;
    Serial.printf("[OTA] Paquete .bee autentico: fw=%s seq=%u payload=%u B. Escribiendo...\n",
                  subidaVersion, subidaSeq, payloadEsperado);
    return true;
}

// =============================================================================
// HTTP PUSH: POST /api/ota   (multipart/form-data, campo "firmware" = archivo .bee)
// =============================================================================
static void manejarSubidaOTA() {
    HTTPUpload &up = srv->upload();

    if (up.status == UPLOAD_FILE_START) {
        subidaError = "";
        subidaCodigoError = 500;
        cabeceraLlena = 0;
        payloadIniciado = false;
        payloadRecibido = 0;
        subidaAuth = seguridadEvaluarAdmin(*srv);
        if (subidaAuth != ResultadoAuth::OK) {
            return; // El handler final responde 401/403/429
        }
        if (otaActivo) {
            fallarSubida(409, "Ya hay una actualizacion en curso");
        } else if (!OTA_PUBKEY_CONFIGURADA) {
            fallarSubida(503, "OTA deshabilitado: llave publica de firma no configurada (ota_pubkey.h)");
        }
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (subidaAuth != ResultadoAuth::OK || subidaError.length() > 0) return;
        esp_task_wdt_reset(); // La subida corre en loopTask: no dejar que el watchdog la reinicie

        const uint8_t *p = up.buf;
        size_t n = up.currentSize;

        // 1) Acumular y validar la cabecera .bee antes de tocar flash
        if (cabeceraLlena < BEE_TAM_CABECERA) {
            size_t tomar = BEE_TAM_CABECERA - cabeceraLlena;
            if (tomar > n) tomar = n;
            memcpy(cabecera + cabeceraLlena, p, tomar);
            cabeceraLlena += tomar;
            p += tomar;
            n -= tomar;
            if (cabeceraLlena == BEE_TAM_CABECERA && !iniciarDesdeCabecera()) {
                return;
            }
        }

        // 2) Payload: hash incremental + escritura
        if (n > 0 && payloadIniciado) {
            if (payloadRecibido + n > payloadEsperado) {
                Update.abort();
                fallarSubida(400, "El payload excede el tamano declarado en la cabecera");
                liberarSistema();
                return;
            }
            mbedtls_sha256_update_ret(&ctxSha, p, n);
            if (Update.write((uint8_t *)p, n) != n) {
                fallarSubida(500, String("Update.write: ") + Update.errorString());
                Update.abort();
                liberarSistema();
                return;
            }
            payloadRecibido += n;
            toggleKeepAlive(); // LED de vida parpadea al ritmo de la subida
        }
    } else if (up.status == UPLOAD_FILE_END) {
        if (subidaAuth != ResultadoAuth::OK || subidaError.length() > 0) return;

        if (!payloadIniciado) {
            fallarSubida(400, "Paquete incompleto: no se recibio la cabecera .bee completa");
            return;
        }
        if (payloadRecibido != payloadEsperado) {
            Update.abort();
            fallarSubida(400, "Paquete truncado: tamano recibido distinto al declarado");
            liberarSistema();
            return;
        }
        uint8_t hash[32];
        mbedtls_sha256_finish_ret(&ctxSha, hash);
        if (memcmp(hash, shaEsperado, 32) != 0) {
            // Se aborta ANTES de Update.end(): la partición de arranque no cambia.
            Update.abort();
            fallarSubida(403, "El hash del firmware no coincide con la cabecera firmada: descartado");
            liberarSistema();
            Serial.println("[OTA][SEC] Hash de payload distinto al firmado. Imagen descartada.");
            return;
        }
        if (!Update.end(true)) {
            fallarSubida(500, String("Update.end: ") + Update.errorString());
            liberarSistema();
            return;
        }
        guardarSecuencia(subidaSeq);
        Serial.printf("[OTA] Imagen %s instalada y verificada (%u B, seq=%u). Reinicio programado.\n",
                      subidaVersion, payloadRecibido, subidaSeq);
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (subidaAuth == ResultadoAuth::OK && otaActivo) {
            Update.abort();
            liberarSistema();
            Serial.println("[OTA] Subida abortada por el cliente.");
        }
    }
}

static void finalizarSubidaOTA() {
    if (subidaAuth != ResultadoAuth::OK) {
        seguridadResponderDenegado(*srv, subidaAuth);
        subidaAuth = ResultadoAuth::SIN_CREDENCIALES; // No reutilizar el resultado en la siguiente petición
        return;
    }
    seguridadCabeceras(*srv);
    if (subidaError.length() > 0) {
        String json = String("{\"status\":\"error\",\"mensaje\":\"") + subidaError + "\"}";
        Serial.printf("[OTA] ERROR: %s\n", subidaError.c_str());
        srv->send(subidaCodigoError, "application/json", json);
        subidaAuth = ResultadoAuth::SIN_CREDENCIALES;
        return;
    }
    String ok = String("{\"status\":\"ok\",\"mensaje\":\"Paquete .bee ") + subidaVersion + " instalado. Reiniciando...\"}";
    srv->send(200, "application/json", ok);
    reinicioProgramadoMs = millis() + 800; // Reinicio no bloqueante en otaProcesar() (mutexSPI sigue retenido)
    if (reinicioProgramadoMs == 0) reinicioProgramadoMs = 1;
    subidaAuth = ResultadoAuth::SIN_CREDENCIALES;
}

// =============================================================================
// /api/info y /api/auth
// =============================================================================
static const char *textoMotivoReset(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_POWERON:   return "POWERON";
        case ESP_RST_SW:        return "SW";
        case ESP_RST_PANIC:     return "PANIC";
        case ESP_RST_INT_WDT:   return "INT_WDT";
        case ESP_RST_TASK_WDT:  return "TASK_WDT";
        case ESP_RST_WDT:       return "WDT";
        case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
        case ESP_RST_BROWNOUT:  return "BROWNOUT";
        case ESP_RST_EXT:       return "EXT";
        default:                return "OTRO";
    }
}

static const char *textoEstadoImagen(esp_ota_img_states_t s) {
    switch (s) {
        case ESP_OTA_IMG_NEW:            return "new";
        case ESP_OTA_IMG_PENDING_VERIFY: return "pending_verify";
        case ESP_OTA_IMG_VALID:          return "valid";
        case ESP_OTA_IMG_INVALID:        return "invalid";
        case ESP_OTA_IMG_ABORTED:        return "aborted";
        default:                         return "undefined";
    }
}

static void manejarInfo() {
    StaticJsonDocument<768> doc;
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t estado = ESP_OTA_IMG_UNDEFINED;
    if (running) esp_ota_get_state_partition(running, &estado);

    uint64_t segFunc = obtenerSegundosFuncionales();
    doc["fw"] = FIRMWARE_VERSION;
    doc["proyecto"] = OTA_PROYECTO_ID;
    doc["marca"] = MARCA_FW;
    doc["slot"] = running ? running->label : "?";
    doc["libreSlotBytes"] = ESP.getFreeSketchSpace();
    doc["imagen"] = textoEstadoImagen(estado);
    doc["validada"] = imagenValidada;
    doc["resetMotivo"] = textoMotivoReset(esp_reset_reason());
    doc["uptime"] = millis() / 1000;
    doc["segFunc"] = segFunc;
    doc["horasFunc"] = round(((double)segFunc / 3600.0) * 100.0) / 100.0;
    doc["arranques"] = conteoArranques;
    doc["heapLibre"] = ESP.getFreeHeap();
    doc["otaActivo"] = otaActivo;
    doc["firmaOtaConfigurada"] = (bool)OTA_PUBKEY_CONFIGURADA;
    doc["seqOta"] = secuenciaAceptada();

    String json;
    serializeJson(doc, json);
    seguridadCabeceras(*srv);
    srv->send(200, "application/json", json);
}

static void manejarAuth() {
    if (!seguridadExigirAdmin(*srv)) return;
    seguridadCabeceras(*srv);
    srv->send(200, "application/json", "{\"status\":\"ok\",\"mensaje\":\"Credenciales validas.\"}");
}

void otaRegistrarRutas(WebServer &servidor) {
    inicializarContadorFuncional();
    srv = &servidor;
    servidor.on("/api/ota", HTTP_POST, finalizarSubidaOTA, manejarSubidaOTA);
    servidor.on("/api/auth", HTTP_POST, manejarAuth);
    servidor.on("/api/info", HTTP_GET, manejarInfo);
}

// =============================================================================
// LOOP: reinicio diferido y confirmación de imagen
// =============================================================================
void otaProcesar() {
    if (statsInicializado && !otaActivo && (millis() - ultimoFlushFuncMs >= INTERVALO_FLUSH_FUNC_MS)) {
        guardarHorasFuncionalesAhora();
    }

    if (reinicioProgramadoMs != 0 && (int32_t)(millis() - reinicioProgramadoMs) >= 0) {
        guardarHorasFuncionalesAhora();
        Serial.println("[OTA] Reiniciando para arrancar la nueva imagen...");
        Serial.flush();
        ESP.restart();
    }

    // Confirmar la imagen solo tras sobrevivir la ventana de salud (loop corriendo + heap sano).
    if (!imagenValidada && !otaActivo && millis() >= OTA_VENTANA_VALIDACION_MS) {
        if (ESP.getFreeHeap() < 20000) {
            return; // Heap anómalo: no confirmar; que decida el bootloader si reinicia
        }
        const esp_partition_t *running = esp_ota_get_running_partition();
        esp_ota_img_states_t estado = ESP_OTA_IMG_UNDEFINED;
        if (running && esp_ota_get_state_partition(running, &estado) == ESP_OK &&
            estado == ESP_OTA_IMG_PENDING_VERIFY) {
            if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
                Serial.println("[OTA] Imagen nueva confirmada como valida (rollback cancelado).");
            }
        }
        imagenValidada = true;
    }
}
