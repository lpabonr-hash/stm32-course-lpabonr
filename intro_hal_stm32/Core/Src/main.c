/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/*          arranque fijo: no cambia entre etapas          */

/*                Librerías necesarias                */
#include "stm32f4xx_hal.h"          // HAL completa: HAL_Init() y los periféricos
#include "system.h"                 // SystemClock_Config() y Error_Handler()
#include "heartbeat.h"              // heartbeat_init(): el latido de LD2
#include "app.h"                    // app_init() y app_loop(): las aporta la etapa elegida en CMake

/*                    Programa principal                    */
int main(void)
{
    HAL_Init();                     // inicia la HAL: SysTick de 1 ms, caché de flash y agrupación de prioridades
    SystemClock_Config();           // configura el reloj: HSI a 16 MHz, sin PLL
    heartbeat_init(250U);           // arranca LD2 con TIM2: cambia cada 250 ms = parpadeo de 2 Hz
    app_init();                     // una sola vez: la configuración de la etapa elegida

    while (1) {                     // bucle infinito: un programa embebido nunca termina
        app_loop();                 // una y otra vez: el trabajo de la etapa elegida
    }
}