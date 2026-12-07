/*  interfaz del latido */

/*Guarda de inclusión*/
#ifndef HEARTBEAT_H                 // si HEARTBEAT_H aún no está definido, procesa este archivo
#define HEARTBEAT_H                 // lo define, para que no se incluya dos veces

/*Librerías necesarias*/
#include <stdbool.h>                // tipo bool y valores true / false
#include <stdint.h>                 // tipos de ancho fijo: uint32_t, etc.

/*Límites del periodo*/
#define HEARTBEAT_MIN_MS    50U     // periodo mínimo permitido: 50 ms (más rápido, el parpadeo no se distingue)
#define HEARTBEAT_MAX_MS  5000U     // periodo máximo permitido: 5 s (más lento, parece que el LED no late)

/*Funciones públicas*/
void     heartbeat_init(uint32_t toggle_ms);        // arranca el LED y el timer; toggle_ms = cada cuántos ms cambia el LED
bool     heartbeat_set_period(uint32_t toggle_ms);  // cambia el periodo; true si se aceptó, false si está fuera de rango (lo usa el comando "blink" en la Etapa 2)
uint32_t heartbeat_get_period(void);                // devuelve el periodo actual en milisegundos

#endif                              // fin de la guarda de inclusión