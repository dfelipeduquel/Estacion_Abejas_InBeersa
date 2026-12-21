/**
 * @file horas_func.h
 * @brief Lógica PURA (sin Arduino ni hardware) del contador de horas de funcionamiento por la REGLA COMÚN del ecosistema.
 *
 * Regla común (cruzable con la estación TerraBit): el hueco entre dos ciclos consecutivos
 *   - <= HORAS_REGLA_MAX_HUECO_S (2 h)  => cuenta como FUNCIONAMIENTO (se suma a funcS);
 *   - >  2 h                            => es una INTERRUPCIÓN y NO cuenta (se suma aparte en interrupS).
 *
 * Este módulo no toca NVS, SD ni RTC: eso vive en horas_persist.{h,cpp}. Así se prueba en el PC (test/).
 * Es independiente del contador histórico por uptime (ota.cpp), que se conserva intacto.
 */

#ifndef HORAS_FUNC_H
#define HORAS_FUNC_H

#include <stdint.h>
#include <stddef.h>

#define HORAS_REGLA_MAX_HUECO_S   7200UL      // 2 h: umbral común del ecosistema
#define HORAS_MAX_SALTO_CREIBLE_S 2592000UL   // 30 d: un hueco mayor se considera hora corrupta, no interrupción real
#define HORAS_CADENCIA_PUBLICACION 12         // Extras a Ubidots una vez cada 12 ciclos (~1 h con ciclos de 5 min)
#define HORAS_REG_TAM             48          // Tamaño del registro serializado (bytes)

/** Estado acumulado. Todos los contadores son monótonos (nunca decrecen). */
struct EstadoHoras {
    uint64_t funcS;          // Segundos de funcionamiento por regla común
    uint64_t interrupS;      // Segundos de interrupción (huecos > 2 h)
    uint32_t ciclos;         // Ciclos de telemetría totales
    uint32_t reiniciosFalla; // Arranques por panic/WDT/brownout
    uint32_t ultimoEpoch;    // Epoch (hora local del RTC) del último ciclo; 0 = ninguno
    uint64_t rachaS;         // Racha continua: segundos desde la última interrupción (hueco > 2 h). NO es monótona (se reinicia)
};

/** Resultado de aplicar un ciclo (para diagnóstico y pruebas). */
enum class ResultadoCiclo : uint8_t {
    PRIMER_CICLO,      // Sin referencia previa: solo se fija la marca
    FUNCIONAMIENTO,    // Hueco <= 2 h: suma a funcS
    INTERRUPCION,      // Hueco > 2 h (creíble): suma a interrupS
    HORA_RETROCEDIO,   // La hora fue hacia atrás o igual: no suma, se re-ancla
    HORA_INCREIBLE     // Salto > 30 d: no suma a nada, se re-ancla
};

/** Calcula el hueco en segundos entre dos epochs. Devuelve false si la hora no avanzó. */
bool horasDeltaEpoch(uint32_t ultimo, uint32_t ahora, uint32_t &deltaS);

/**
 * Aplica un ciclo dado el hueco ya calculado (deltaS) y la nueva marca de hora.
 * - `hayReferencia=false` => primer ciclo (no hay hueco que evaluar).
 * - `horaAvanzo=false`    => la hora retrocedió/no avanzó (deltaS se ignora).
 * Siempre incrementa `ciclos`. `rachaS` crece con el funcionamiento y vuelve a 0 ante una interrupción o una hora increíble.
 */
ResultadoCiclo horasAplicarCiclo(EstadoHoras &st, bool hayReferencia, bool horaAvanzo, uint32_t deltaS, uint32_t epochAhora);

/** true si en este ciclo (ya contado en st.ciclos) toca publicar los extras: ciclos 1, 13, 25, ... */
bool horasTocaPublicar(uint32_t ciclos);

/** CRC-32 (IEEE 802.3, polinomio reflejado 0xEDB88320). */
uint32_t horasCrc32(const uint8_t *datos, size_t n);

/** Serializa en 48 bytes little-endian con magic, versión y CRC. */
void horasSerializar(const EstadoHoras &st, uint8_t out[HORAS_REG_TAM]);

/** Deserializa y valida magic/versión/CRC. Devuelve false si el registro es inválido (no modifica `st`). */
bool horasDeserializar(const uint8_t in[HORAS_REG_TAM], EstadoHoras &st);

/**
 * Concilia candidatos VÁLIDOS (NVS-A, NVS-B, SD, ...): los contadores monótonos (funcS, interrupS, ciclos,
 * reiniciosFalla, ultimoEpoch) toman el máximo; `rachaS`, que se reinicia, se toma del candidato MÁS AVANZADO
 * (mayor `ciclos`; desempate por mayor funcS) para no resucitar una racha vieja. Devuelve false si no hay válidos.
 */
bool horasConciliar(const EstadoHoras *cands, const bool *validos, size_t n, EstadoHoras &out);

/** Horas con 2 decimales a partir de segundos (redondeo al centésimo). */
double horasDesdeSegundos(uint64_t s);

#endif // HORAS_FUNC_H
