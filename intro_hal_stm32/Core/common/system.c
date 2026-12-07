/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/*          reloj del sistema y manejo de errores          */

/*                Librerías necesarias                */
#include "stm32f4xx_hal.h"          // HAL completa: RCC, FLASH, etc.
#include "system.h"                 // las declaraciones de este módulo

/*                Configuración del reloj                */
void SystemClock_Config(void)       // sin static: main.c la llama desde otro archivo
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};     // configuración del oscilador, en cero
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};     // configuración de los buses de reloj, en cero

    /*                Oscilador                */
    // el HSI ya está encendido al resetear: se confirma y se usa
    RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;         // se configura el oscilador interno HSI
    RCC_OscInitStruct.HSIState            = RCC_HSI_ON;                     // HSI encendido
    RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;     // calibración de fábrica
    RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_NONE;                   // sin PLL: la configuración más simple
    HAL_RCC_OscConfig(&RCC_OscInitStruct);                                  // aplica la configuración del oscilador

    /*                Buses                */
    // se elige el HSI como SYSCLK y todos los divisores de bus en 1
    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_SYSCLK |   // reloj del sistema
                                       RCC_CLOCKTYPE_HCLK   |   // reloj del núcleo y la memoria (AHB)
                                       RCC_CLOCKTYPE_PCLK1  |   // reloj del bus de periféricos APB1
                                       RCC_CLOCKTYPE_PCLK2;     // reloj del bus de periféricos APB2
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_HSI;    // la fuente del SYSCLK es el HSI
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;         // HCLK = 16 MHz
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;           // APB1 = 16 MHz
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;           // APB2 = 16 MHz

    /*                Memoria flash                */
    // FLASH_LATENCY_0 = cero estados de espera, correcto para 16 MHz
    HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0);   // aplica la configuración de los buses
}

/*                Manejo de errores                */
void Error_Handler(void)            // se llama cuando algo falla de forma irrecuperable
{
    __disable_irq();                // detiene toda interrupción: el heartbeat se congela y se nota que la CPU quedó trabada
    while (1) {                     // bucle infinito
        // quédate aquí; el depurador muestra dónde terminaste
    }
}