/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
#ifndef SYSTEM_H
#define SYSTEM_H

#include "stm32f4xx_hal.h"

void SystemClock_Config(void);              // HSI 16 MHz -> PLL -> SYSCLK 100 MHz
void Error_Handler(void);                   // se queda aquí si algo de la HAL falla

#endif
