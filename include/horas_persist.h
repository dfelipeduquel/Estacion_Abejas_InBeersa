/**
 * @file horas_persist.h
 * @brief Persistencia redundante (NVS A/B + MicroSD, todo con CRC) del contador de horas por regla común.
 *
 * Se escribe en CADA ciclo de telemetría (5 min), no cada 15 min: la pérdida máxima ante un corte de energía
 * pasa de ~15 min a <= 1 ciclo. Al arrancar se concilia el valor más avanzado entre los candidatos válidos.
 * Debe llamarse desde loopTask (mismo hilo que el resto de NVS); la SD se protege con mutexSPI.
 */

#ifndef HORAS_PERSIST_H
#define HORAS_PERSIST_H

#include "horas_func.h"

/** Carga/concilia (NVS-A, NVS-B, SD), cuenta el reinicio por falla y persiste. Llamar tras inicializarComunicaciones(). */
void horasIniciar();

/** Registra un ciclo de telemetría (aplica la regla de 2 h y persiste). Llamar una vez por ciclo, antes de publicar. */
void horasRegistrarCiclo();

/** Copia del estado actual. */
EstadoHoras horasObtener();

/** Resultado del último ciclo registrado (diagnóstico). */
ResultadoCiclo horasUltimoResultado();

#endif // HORAS_PERSIST_H
