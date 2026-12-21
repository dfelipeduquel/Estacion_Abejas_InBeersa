/**
 * @file horas_persist.cpp
 * @brief Persistencia NVS A/B + MicroSD con CRC y conciliación del contador de horas (regla común de 2 h).
 */

#include "horas_persist.h"
#include "config_pins.h"
#include "globals.h"
#include "ota.h"
#include "sensors.h"
#include "storage.h"
#include <Preferences.h>
#include <SD.h>
#include <esp_system.h>

static const char *NVS_ESPACIO_HORAS = "inbeersa_h";
static const char *NVS_CLAVE_A = "rA";
static const char *NVS_CLAVE_B = "rB";
static const char *RUTA_SD_HORAS = "/horas.dat";
static const uint32_t TIMEOUT_MUTEX_SD_MS = 2000; // << WDT de loop (60 s)

static EstadoHoras estado = {0, 0, 0, 0, 0, 0};
static bool iniciado = false;
static bool cicloPrevioEnSesion = false;
static unsigned long ultimoCicloMs = 0;
static ResultadoCiclo ultimoResultado = ResultadoCiclo::PRIMER_CICLO;

static bool esReinicioPorFalla(esp_reset_reason_t r) {
    return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT ||
           r == ESP_RST_WDT || r == ESP_RST_BROWNOUT;
}

static bool leerNVS(const char *clave, EstadoHoras &out) {
    Preferences p;
    if (!p.begin(NVS_ESPACIO_HORAS, true)) return false;
    uint8_t buf[HORAS_REG_TAM];
    size_t n = p.getBytes(clave, buf, sizeof(buf));
    p.end();
    return (n == HORAS_REG_TAM) && horasDeserializar(buf, out);
}

static bool leerSD(EstadoHoras &out) {
    if (!esSDDisponible()) return false;
    if (mutexSPI != nullptr && xSemaphoreTake(mutexSPI, pdMS_TO_TICKS(TIMEOUT_MUTEX_SD_MS)) != pdTRUE) return false;
    bool ok = false;
    if (SD.exists(RUTA_SD_HORAS)) {
        File f = SD.open(RUTA_SD_HORAS, FILE_READ);
        if (f) {
            uint8_t buf[HORAS_REG_TAM];
            ok = (f.read(buf, sizeof(buf)) == (int)HORAS_REG_TAM) && horasDeserializar(buf, out);
            f.close();
        }
    }
    if (mutexSPI != nullptr) xSemaphoreGive(mutexSPI);
    return ok;
}

static bool escribirNVS(const char *clave, const uint8_t *buf) {
    Preferences p;
    if (!p.begin(NVS_ESPACIO_HORAS, false)) return false;
    size_t n = p.putBytes(clave, buf, HORAS_REG_TAM);
    p.end();
    return n == HORAS_REG_TAM;
}

static bool escribirSD(const uint8_t *buf) {
    if (!esSDDisponible()) return false;
    if (mutexSPI != nullptr && xSemaphoreTake(mutexSPI, pdMS_TO_TICKS(TIMEOUT_MUTEX_SD_MS)) != pdTRUE) return false;
    bool ok = false;
    File f = SD.open(RUTA_SD_HORAS, FILE_WRITE); // FILE_WRITE trunca: el registro es de tamaño fijo (48 B)
    if (f) {
        ok = (f.write(buf, HORAS_REG_TAM) == HORAS_REG_TAM);
        f.close();
    }
    if (mutexSPI != nullptr) xSemaphoreGive(mutexSPI);
    return ok;
}

/** Persiste el estado en NVS (ranura alterna por paridad de ciclos) y SD. Devuelve cuántos destinos confirmaron. */
static int persistir() {
    uint8_t buf[HORAS_REG_TAM];
    horasSerializar(estado, buf);
    int ok = 0;
    if (escribirNVS((estado.ciclos & 1U) ? NVS_CLAVE_A : NVS_CLAVE_B, buf)) ok++;
    if (escribirSD(buf)) ok++;
    if (ok == 0) {
        Serial.println("[HORAS] ALERTA: no se pudo persistir en NVS ni en SD.");
    }
    return ok;
}

void horasIniciar() {
    if (iniciado) return;

    EstadoHoras cands[3] = {{0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}};
    bool validos[3] = {
        leerNVS(NVS_CLAVE_A, cands[0]),
        leerNVS(NVS_CLAVE_B, cands[1]),
        leerSD(cands[2])
    };

    EstadoHoras conciliado;
    bool hayHistorial = horasConciliar(cands, validos, 3, conciliado);
    if (hayHistorial) {
        estado = conciliado;
    } else {
        // Primer arranque con esta funcionalidad (o todo corrupto): semilla = max(semilla de config, contador histórico por uptime)
        uint64_t semilla = (uint64_t)HORAS_FUNC_BASE_S;
        uint64_t uptimeAcum = obtenerSegundosFuncionales();
        if (uptimeAcum > semilla) semilla = uptimeAcum;
        // La racha y la marca de referencia vienen del libro (docs/libro_horas.json): el primer ciclo medira el hueco contra
        // HORAS_SEMILLA_EPOCH y continuara o reiniciara la racha segun la regla de 2 h.
        estado = {semilla, 0, 0, 0, (uint32_t)HORAS_SEMILLA_EPOCH, (uint64_t)HORAS_RACHA_BASE_S};
        Serial.printf("[HORAS] Sin registro valido (NVS-A=%d NVS-B=%d SD=%d). Semilla = %llu s, racha = %llu s, ref. epoch %lu\n",
                      validos[0], validos[1], validos[2], (unsigned long long)semilla,
                      (unsigned long long)HORAS_RACHA_BASE_S, (unsigned long)HORAS_SEMILLA_EPOCH);
    }
    // La semilla de config actua como cota inferior: permite corregir la historia reflasheando con un valor mayor de la SD.
    if (estado.funcS < (uint64_t)HORAS_FUNC_BASE_S) estado.funcS = (uint64_t)HORAS_FUNC_BASE_S;

    esp_reset_reason_t motivo = esp_reset_reason();
    if (esReinicioPorFalla(motivo)) {
        estado.reiniciosFalla++;
        Serial.printf("[HORAS] Reinicio por falla detectado (motivo=%d). reinicios_falla=%u\n", (int)motivo, estado.reiniciosFalla);
    }

    iniciado = true;
    persistir(); // Persistir ya: si el equipo vuelve a caer antes del primer ciclo, el conteo de fallas no se pierde
    Serial.printf("[HORAS] Regla comun: %.2f h funcion, racha %.2f h, %.2f h interrupcion, %u ciclos, %u reinicios_falla (fuentes validas: A=%d B=%d SD=%d)\n",
                  horasDesdeSegundos(estado.funcS), horasDesdeSegundos(estado.rachaS), horasDesdeSegundos(estado.interrupS), estado.ciclos,
                  estado.reiniciosFalla, validos[0], validos[1], validos[2]);
}

void horasRegistrarCiclo() {
    if (!iniciado) return;

    unsigned long ahoraMs = millis();
    uint32_t epoch = 0;
    bool hayHora = obtenerEpochRTC(epoch);

    bool hayRef = false, avanzo = false;
    uint32_t delta = 0;

    if (cicloPrevioEnSesion) {
        // Dentro de la misma sesion se usa millis(): monotono, inmune a saltos de NTP/RTC.
        hayRef = true;
        avanzo = true;
        delta = (uint32_t)((ahoraMs - ultimoCicloMs) / 1000UL);
    } else if (hayHora && estado.ultimoEpoch != 0) {
        // Primer ciclo tras un arranque: el hueco con el ultimo ciclo previo solo se sabe por la hora de pared.
        hayRef = true;
        avanzo = horasDeltaEpoch(estado.ultimoEpoch, epoch, delta);
    }
    // else: sin referencia (primer ciclo historico, o arranque sin hora confiable): solo se ancla.

    ultimoResultado = horasAplicarCiclo(estado, hayRef, avanzo, delta, hayHora ? epoch : 0);
    cicloPrevioEnSesion = true;
    ultimoCicloMs = ahoraMs;

    persistir();
    Serial.printf("[HORAS] ciclo #%u resultado=%d delta=%us | funcion=%.2f h interrup=%.2f h\n",
                  estado.ciclos, (int)ultimoResultado, delta,
                  horasDesdeSegundos(estado.funcS), horasDesdeSegundos(estado.interrupS));
}

EstadoHoras horasObtener() {
    return estado;
}

ResultadoCiclo horasUltimoResultado() {
    return ultimoResultado;
}
