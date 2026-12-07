/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
#ifndef HEARTBEAT_H
#define HEARTBEAT_H

#include <stdint.h>
#include <stdbool.h>

#define HEARTBEAT_MIN_MS   50U              // periodo mínimo aceptado (ms)
#define HEARTBEAT_MAX_MS   2000U            // periodo máximo aceptado (ms)

void     heartbeat_init(uint32_t toggle_ms);        // arranca el latido: el LED cambia cada toggle_ms
bool     heartbeat_set_period(uint32_t toggle_ms);  // cambia el periodo (true si se aceptó)
uint32_t heartbeat_get_period(void);                // devuelve el periodo actual en ms

#endif
