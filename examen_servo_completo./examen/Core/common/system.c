/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
/* reloj del sistema a 100 MHz y manejo de errores */

#include "system.h"

/* Reloj: HSI 16 MHz -> /M -> x N -> /P = 100 MHz                      */
/*   VCO = 16 MHz / 8 * 100 = 200 MHz ; SYSCLK = 200 MHz / 2 = 100 MHz */
/*   AHB = 100 MHz, APB1 = 50 MHz (timers x2 = 100 MHz), APB2 = 100 MHz */
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};           // configuración de osciladores y PLL, en cero
    RCC_ClkInitTypeDef clk = {0};           // configuración de buses, en cero

    __HAL_RCC_PWR_CLK_ENABLE();             // reloj del bloque de energía
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);   // escala 1: necesaria para 100 MHz

    osc.OscillatorType      = RCC_OSCILLATORTYPE_HSI;       // se usa el oscilador interno
    osc.HSIState            = RCC_HSI_ON;                   // HSI encendido
    osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;   // calibración de fábrica
    osc.PLL.PLLState        = RCC_PLL_ON;                   // PLL encendido
    osc.PLL.PLLSource       = RCC_PLLSOURCE_HSI;            // el PLL toma la HSI
    osc.PLL.PLLM            = 8;                            // 16 MHz / 8 = 2 MHz de entrada al VCO
    osc.PLL.PLLN            = 100;                          // 2 MHz x 100 = 200 MHz de VCO
    osc.PLL.PLLP            = RCC_PLLP_DIV2;                // 200 MHz / 2 = 100 MHz de SYSCLK
    osc.PLL.PLLQ            = 4;                            // no se usa, pero debe ser válido
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {                // aplica la configuración; si falla...
        Error_Handler();                                    // ...se detiene todo
    }

    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                       | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;   // buses a configurar
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;           // SYSCLK sale del PLL
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;                   // AHB = 100 MHz
    clk.APB1CLKDivider = RCC_HCLK_DIV2;                     // APB1 = 50 MHz (máximo permitido)
    clk.APB2CLKDivider = RCC_HCLK_DIV1;                     // APB2 = 100 MHz
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_3) != HAL_OK) {   // 3 estados de espera de flash a 100 MHz
        Error_Handler();
    }
}

void Error_Handler(void)
{
    __disable_irq();                        // apaga las interrupciones
    while (1) {                             // se queda aquí: el LED de estado se congela
    }
}
