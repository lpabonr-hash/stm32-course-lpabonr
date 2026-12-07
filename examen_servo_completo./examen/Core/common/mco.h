/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
#ifndef MCO_H
#define MCO_H

#include <stdint.h>

#define MCO_HSI   0                         // oscilador interno de 16 MHz
#define MCO_LSE   1                         // cristal externo de 32.768 kHz
#define MCO_PLL   2                         // salida del PLL (100 MHz)

void        mco_init(void);                 // arranca el LSE y deja MCO1 activo en PA8 (PLL / 5)
uint8_t     mco_set_fuente(uint8_t fuente); // 0 = ok, 1 = el LSE no está listo
void        mco_set_div(uint8_t div);       // preescaler 1..5
const char *mco_nombre_fuente(void);        // "HSI", "LSE" o "PLL"
uint8_t     mco_get_div(void);              // preescaler actual

#endif
