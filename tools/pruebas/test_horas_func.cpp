// Pruebas nativas (PC) de la lógica pura de horas de funcionamiento. Sin Unity ni red: solo g++.
//   g++ -std=gnu++17 -Wall -Wextra -Iinclude tools/pruebas/test_horas_func.cpp src/horas_func.cpp -o test_horas && ./test_horas
// Devuelve 0 si todo pasa, 1 si algo falla.

#include "horas_func.h"
#include <stdio.h>
#include <string.h>

static int fallos = 0, total = 0;
#define CHECK(cond) do { total++; if (!(cond)) { fallos++; printf("FALLA %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

static const uint32_t T0 = 1800000000UL; // epoch arbitrario (>2024)

static void test_regla_2h() {
    EstadoHoras st = {0, 0, 0, 0, 0, 0};
    // Primer ciclo: solo ancla
    CHECK(horasAplicarCiclo(st, false, false, 0, T0) == ResultadoCiclo::PRIMER_CICLO);
    CHECK(st.funcS == 0 && st.interrupS == 0 && st.ciclos == 1 && st.ultimoEpoch == T0);
    // 5 min: funcionamiento
    uint32_t d;
    CHECK(horasDeltaEpoch(st.ultimoEpoch, T0 + 300, d) && d == 300);
    CHECK(horasAplicarCiclo(st, true, true, d, T0 + 300) == ResultadoCiclo::FUNCIONAMIENTO);
    CHECK(st.funcS == 300 && st.ciclos == 2 && st.rachaS == 300);
    // Exactamente 2 h: cuenta (<=)
    uint32_t t = T0 + 300;
    CHECK(horasDeltaEpoch(t, t + 7200, d));
    CHECK(horasAplicarCiclo(st, true, true, d, t + 7200) == ResultadoCiclo::FUNCIONAMIENTO);
    CHECK(st.funcS == 300 + 7200 && st.interrupS == 0 && st.rachaS == 300 + 7200);
    // 2 h + 1 s: interrupción, NO cuenta como funcionamiento
    t += 7200;
    CHECK(horasDeltaEpoch(t, t + 7201, d));
    CHECK(horasAplicarCiclo(st, true, true, d, t + 7201) == ResultadoCiclo::INTERRUPCION);
    CHECK(st.funcS == 7500 && st.interrupS == 7201 && st.rachaS == 0); // La interrupcion reinicia la racha
}

static void test_hora_mala() {
    EstadoHoras st = {1000, 0, 5, 0, T0, 800};
    uint32_t d;
    // Hora retrocede
    CHECK(!horasDeltaEpoch(T0, T0 - 3600, d));
    CHECK(horasAplicarCiclo(st, true, false, 0, T0 - 3600) == ResultadoCiclo::HORA_RETROCEDIO);
    CHECK(st.funcS == 1000 && st.ultimoEpoch == T0 - 3600 && st.ciclos == 6 && st.rachaS == 800); // retroceso: la racha se conserva
    // Misma hora (no avanzó)
    CHECK(!horasDeltaEpoch(T0, T0, d));
    // Salto de > 30 d (p. ej. RTC a fecha de compilación): no suma a nada
    CHECK(horasDeltaEpoch(T0, T0 + 40UL * 86400UL, d));
    CHECK(horasAplicarCiclo(st, true, true, d, T0 + 40UL * 86400UL) == ResultadoCiclo::HORA_INCREIBLE);
    CHECK(st.funcS == 1000 && st.interrupS == 0 && st.rachaS == 0); // hora increible: continuidad desconocida
}

static void test_sin_hora_conserva_marca() {
    EstadoHoras st = {0, 0, 0, 0, T0, 0};
    // Sin hora válida (epoch 0): suma por delta de millis si el llamador lo calcula, y NO borra la marca
    CHECK(horasAplicarCiclo(st, true, true, 300, 0) == ResultadoCiclo::FUNCIONAMIENTO);
    CHECK(st.funcS == 300 && st.ultimoEpoch == T0);
}

static void test_semilla_con_epoch() {
    // Semilla del libro: 876025 s totales, racha 580139 s, referencia = ultimo dato de la SD (2026-12-19 08:13:42)
    const uint32_t EPOCH_SEMILLA = 1797668022UL;
    EstadoHoras st = {876025ULL, 0, 0, 0, EPOCH_SEMILLA, 580139ULL};
    uint32_t d;
    // Caso A: la estacion siguio en marcha y el primer ciclo llega 10 min despues => la racha CONTINUA
    CHECK(horasDeltaEpoch(st.ultimoEpoch, EPOCH_SEMILLA + 600, d));
    CHECK(horasAplicarCiclo(st, true, true, d, EPOCH_SEMILLA + 600) == ResultadoCiclo::FUNCIONAMIENTO);
    CHECK(st.funcS == 876025ULL + 600 && st.rachaS == 580139ULL + 600);
    // Caso B: el primer ciclo llega 2 dias despues sin datos intermedios => interrupcion, racha a 0, total intacto
    EstadoHoras s2 = {876025ULL, 0, 0, 0, EPOCH_SEMILLA, 580139ULL};
    CHECK(horasDeltaEpoch(s2.ultimoEpoch, EPOCH_SEMILLA + 172800UL, d));
    CHECK(horasAplicarCiclo(s2, true, true, d, EPOCH_SEMILLA + 172800UL) == ResultadoCiclo::INTERRUPCION);
    CHECK(s2.funcS == 876025ULL && s2.interrupS == 172800ULL && s2.rachaS == 0);
}

static void test_cadencia() {
    int publicaciones = 0;
    for (uint32_t c = 1; c <= 24; c++) if (horasTocaPublicar(c)) publicaciones++;
    CHECK(publicaciones == 2);
    CHECK(horasTocaPublicar(1) && !horasTocaPublicar(2) && !horasTocaPublicar(12) && horasTocaPublicar(13) && horasTocaPublicar(25));
    CHECK(!horasTocaPublicar(0));
}

static void test_crc_y_serializacion() {
    // Vector estándar CRC-32("123456789") = 0xCBF43926
    const uint8_t v[] = {'1','2','3','4','5','6','7','8','9'};
    CHECK(horasCrc32(v, 9) == 0xCBF43926UL);

    EstadoHoras a = {651780ULL + 12345, 7201, 4242, 3, T0, 580139};
    uint8_t buf[HORAS_REG_TAM];
    horasSerializar(a, buf);
    EstadoHoras b = {0, 0, 0, 0, 0, 0};
    CHECK(horasDeserializar(buf, b));
    CHECK(b.funcS == a.funcS && b.interrupS == a.interrupS && b.ciclos == a.ciclos &&
          b.reiniciosFalla == a.reiniciosFalla && b.ultimoEpoch == a.ultimoEpoch && b.rachaS == a.rachaS);

    // Cualquier bit corrupto debe invalidar el registro
    for (size_t i = 0; i < HORAS_REG_TAM; i++) { // cada bit de los 48 bytes
        for (int bit = 0; bit < 8; bit++) {
            uint8_t malo[HORAS_REG_TAM];
            memcpy(malo, buf, HORAS_REG_TAM);
            malo[i] ^= (uint8_t)(1u << bit);
            EstadoHoras c = {9, 9, 9, 9, 9, 9};
            CHECK(!horasDeserializar(malo, c));
            CHECK(c.funcS == 9); // no modifica salida si es inválido
        }
    }
    // Registro de ceros (NVS/SD vacíos) inválido
    uint8_t ceros[HORAS_REG_TAM] = {0};
    EstadoHoras z;
    CHECK(!horasDeserializar(ceros, z));
}

static void test_conciliacion() {
    EstadoHoras c[3] = {
        {1000, 0, 10, 1, T0, 1000},          // NVS-A (vieja)
        {2000, 50, 20, 1, T0 + 600, 90},     // NVS-B (más avanzada; la racha se reinició a 90 s)
        {1500, 0, 15, 2, T0 + 300, 1500}     // SD (reinicios_falla más alto)
    };
    bool v[3] = {true, true, true};
    EstadoHoras o;
    CHECK(horasConciliar(c, v, 3, o));
    CHECK(o.funcS == 2000 && o.interrupS == 50 && o.ciclos == 20 && o.reiniciosFalla == 2 && o.ultimoEpoch == T0 + 600);
    CHECK(o.rachaS == 90); // racha del registro MÁS AVANZADO, no el máximo (no resucita una racha vieja)

    // Si la más avanzada está corrupta (inválida), se usa el mejor válido
    v[1] = false;
    CHECK(horasConciliar(c, v, 3, o));
    CHECK(o.funcS == 1500 && o.ciclos == 15 && o.rachaS == 1500);

    // Ninguno válido
    bool nv[3] = {false, false, false};
    EstadoHoras prev = {7, 7, 7, 7, 7, 7};
    EstadoHoras o2 = prev;
    CHECK(!horasConciliar(c, nv, 3, o2));
    CHECK(o2.funcS == 7); // intacto
}

static void test_perdida_corte_energia() {
    // Simula 1 día de ciclos de 5 min con un corte de 3 h a mitad: la regla excluye las 3 h
    EstadoHoras st = {0, 0, 0, 0, 0, 0};
    uint32_t t = T0;
    horasAplicarCiclo(st, false, false, 0, t);
    for (int i = 0; i < 144; i++) { t += 300; horasAplicarCiclo(st, true, true, 300, t); }       // 12 h
    t += 3 * 3600; horasAplicarCiclo(st, true, true, 3 * 3600, t);                                // corte de 3 h
    for (int i = 0; i < 144; i++) { t += 300; horasAplicarCiclo(st, true, true, 300, t); }       // 12 h
    CHECK(st.funcS == 2UL * 144 * 300);        // 24 h exactas de funcionamiento
    CHECK(st.interrupS == 3UL * 3600);
    CHECK(st.rachaS == 144UL * 300);           // la racha vigente son solo las 12 h posteriores al corte
    CHECK(horasDesdeSegundos(st.funcS) == 24.0);
    CHECK(horasDesdeSegundos(651780ULL) == 181.05);
}

int main() {
    test_regla_2h();
    test_hora_mala();
    test_sin_hora_conserva_marca();
    test_semilla_con_epoch();
    test_cadencia();
    test_crc_y_serializacion();
    test_conciliacion();
    test_perdida_corte_energia();
    printf("%d comprobaciones, %d fallos\n", total, fallos);
    return fallos ? 1 : 0;
}
