/**
 * @file horas_func.cpp
 * @brief Implementación de la lógica pura de horas de funcionamiento (regla común de 2 h). Sin dependencias de hardware.
 */

#include "horas_func.h"
#include <string.h>

static const uint32_t HORAS_MAGIC = 0x314E4648UL; // "HFN1" en little-endian
static const uint16_t HORAS_VERSION_REG = 2;

bool horasDeltaEpoch(uint32_t ultimo, uint32_t ahora, uint32_t &deltaS) {
    if (ahora <= ultimo) {
        deltaS = 0;
        return false;
    }
    deltaS = ahora - ultimo;
    return true;
}

ResultadoCiclo horasAplicarCiclo(EstadoHoras &st, bool hayReferencia, bool horaAvanzo, uint32_t deltaS, uint32_t epochAhora) {
    st.ciclos++;
    ResultadoCiclo r;

    if (!hayReferencia) {
        r = ResultadoCiclo::PRIMER_CICLO;
    } else if (!horaAvanzo) {
        r = ResultadoCiclo::HORA_RETROCEDIO;
    } else if (deltaS > HORAS_MAX_SALTO_CREIBLE_S) {
        st.rachaS = 0; // Continuidad desconocida: no se afirma
        r = ResultadoCiclo::HORA_INCREIBLE;
    } else if (deltaS <= HORAS_REGLA_MAX_HUECO_S) {
        st.funcS += deltaS;
        st.rachaS += deltaS;
        r = ResultadoCiclo::FUNCIONAMIENTO;
    } else {
        st.interrupS += deltaS;
        st.rachaS = 0;
        r = ResultadoCiclo::INTERRUPCION;
    }

    if (epochAhora != 0) {
        st.ultimoEpoch = epochAhora; // Re-ancla siempre que haya hora válida
    }
    return r;
}

bool horasTocaPublicar(uint32_t ciclos) {
    if (ciclos == 0) return false;
    return ((ciclos - 1) % HORAS_CADENCIA_PUBLICACION) == 0;
}

uint32_t horasCrc32(const uint8_t *datos, size_t n) {
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0; i < n; i++) {
        crc ^= datos[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
        }
    }
    return ~crc;
}

static void escribirU16(uint8_t *p, uint16_t v) { p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; }
static void escribirU32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (v >> (8 * i)) & 0xFF; }
static void escribirU64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)((v >> (8 * i)) & 0xFF); }
static uint16_t leerU16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t leerU32(const uint8_t *p) { uint32_t v = 0; for (int i = 0; i < 4; i++) v |= ((uint32_t)p[i]) << (8 * i); return v; }
static uint64_t leerU64(const uint8_t *p) { uint64_t v = 0; for (int i = 0; i < 8; i++) v |= ((uint64_t)p[i]) << (8 * i); return v; }

// Layout v2: 0 magic(4) | 4 version(2) | 6 reservado(2) | 8 funcS(8) | 16 interrupS(8) | 24 rachaS(8) | 32 ciclos(4)
//            | 36 reiniciosFalla(4) | 40 ultimoEpoch(4) | 44 crc32(4 sobre bytes 0..43)
void horasSerializar(const EstadoHoras &st, uint8_t out[HORAS_REG_TAM]) {
    memset(out, 0, HORAS_REG_TAM);
    escribirU32(out + 0, HORAS_MAGIC);
    escribirU16(out + 4, HORAS_VERSION_REG);
    escribirU64(out + 8, st.funcS);
    escribirU64(out + 16, st.interrupS);
    escribirU64(out + 24, st.rachaS);
    escribirU32(out + 32, st.ciclos);
    escribirU32(out + 36, st.reiniciosFalla);
    escribirU32(out + 40, st.ultimoEpoch);
    escribirU32(out + 44, horasCrc32(out, 44));
}

bool horasDeserializar(const uint8_t in[HORAS_REG_TAM], EstadoHoras &st) {
    if (leerU32(in + 0) != HORAS_MAGIC) return false;
    if (leerU16(in + 4) != HORAS_VERSION_REG) return false;
    if (leerU32(in + 44) != horasCrc32(in, 44)) return false;
    st.funcS = leerU64(in + 8);
    st.interrupS = leerU64(in + 16);
    st.rachaS = leerU64(in + 24);
    st.ciclos = leerU32(in + 32);
    st.reiniciosFalla = leerU32(in + 36);
    st.ultimoEpoch = leerU32(in + 40);
    return true;
}

bool horasConciliar(const EstadoHoras *cands, const bool *validos, size_t n, EstadoHoras &out) {
    bool alguno = false;
    EstadoHoras r = {0, 0, 0, 0, 0, 0};
    size_t mejor = 0;
    for (size_t i = 0; i < n; i++) {
        if (!validos[i]) continue;
        if (!alguno || cands[i].ciclos > cands[mejor].ciclos ||
            (cands[i].ciclos == cands[mejor].ciclos && cands[i].funcS > cands[mejor].funcS)) {
            mejor = i;
        }
        alguno = true;
        if (cands[i].funcS > r.funcS) r.funcS = cands[i].funcS;
        if (cands[i].interrupS > r.interrupS) r.interrupS = cands[i].interrupS;
        if (cands[i].ciclos > r.ciclos) r.ciclos = cands[i].ciclos;
        if (cands[i].reiniciosFalla > r.reiniciosFalla) r.reiniciosFalla = cands[i].reiniciosFalla;
        if (cands[i].ultimoEpoch > r.ultimoEpoch) r.ultimoEpoch = cands[i].ultimoEpoch;
    }
    if (alguno) {
        r.rachaS = cands[mejor].rachaS; // La racha se reinicia: se toma del registro más avanzado, no del máximo
        out = r;
    }
    return alguno;
}

double horasDesdeSegundos(uint64_t s) {
    double h = (double)s / 3600.0;
    return (double)(long long)(h * 100.0 + 0.5) / 100.0;
}
