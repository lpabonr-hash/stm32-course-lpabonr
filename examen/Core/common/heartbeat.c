/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
/* latido del sistema: el LED de estado parpadea con TIM2 (PH1, visible en la tarjeta) */


/* ---------- Librerías ---------- */
#include "stm32f4xx_hal.h"                  // HAL completa: GPIO, RCC, TIM, NVIC
#include "heartbeat.h"                      // la interfaz pública de este módulo (y HEARTBEAT_MIN_MS / MAX_MS)
#include "system.h"                         // para poder llamar a Error_Handler()

/* ---------- Configuración del hardware ---------- */
#define HB_TIM       TIM2                   // timer que usa el heartbeat (para cambiarlo, se cambia aquí)
#define HB_TICK_HZ   10000U                 // el contador corre a 10 kHz: 1 tick = 0.1 ms
#define HB_LED_PORT  GPIOH                  // puerto del LED
#define HB_LED_PIN   GPIO_PIN_1             // pin del LED: PH1

/* ---------- Variables privadas ---------- */
static TIM_HandleTypeDef htim_hb;           // handle del timer; static = solo este archivo lo puede tocar
static volatile uint32_t hb_period_ms;      // periodo actual en ms; volatile porque se lee y se escribe desde distintos contextos


/* Reloj real del timer */

// TIM2 está en el bus APB1: su reloj es PCLK1, o el doble de PCLK1 si el divisor de APB1 no es 1
static uint32_t hb_timer_clock_hz(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();                        // frecuencia del bus APB1 en Hz
    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {      // ¿el divisor de APB1 es 1?
        return pclk1;                                               // sí: el timer usa exactamente PCLK1
    }
    return 2U * pclk1;                                              // no: el hardware duplica el reloj del timer (100 MHz)
}


/* Inicialización del heartbeat                          */

void heartbeat_init(uint32_t toggle_ms)     // toggle_ms = cada cuántos ms cambia el LED
{
    GPIO_InitTypeDef gpio = {0};            // estructura de configuración del pin, en cero

    /* ---------- 1. Relojes ---------- */
    __HAL_RCC_GPIOH_CLK_ENABLE();           // enciende el reloj del puerto H (para el LED)
    __HAL_RCC_TIM2_CLK_ENABLE();            // enciende el reloj del TIM2

    /* ---------- 2. Pin del LED ---------- */
    gpio.Pin   = HB_LED_PIN;                // pin PH1
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;       // salida push-pull
    gpio.Pull  = GPIO_NOPULL;               // sin resistencia pull-up ni pull-down
    gpio.Speed = GPIO_SPEED_FREQ_LOW;       // velocidad baja: sobra para un LED
    HAL_GPIO_Init(HB_LED_PORT, &gpio);      // aplica la configuración al hardware

    /* ---------- 3. Registros del timer ---------- */
    hb_period_ms = toggle_ms;                                           // guarda el periodo pedido
    htim_hb.Instance               = HB_TIM;                            // cuál timer se configura
    htim_hb.Init.Prescaler         = (hb_timer_clock_hz() / HB_TICK_HZ) - 1U;   // divide el reloj para tener 10 kHz (se resta 1 porque el hardware cuenta PSC+1)
    htim_hb.Init.CounterMode       = TIM_COUNTERMODE_UP;                // cuenta hacia arriba
    htim_hb.Init.Period            = (toggle_ms * (HB_TICK_HZ / 1000U)) - 1U;   // valor de recarga: ms × 10 ticks por ms, menos 1
    htim_hb.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;            // sin división extra del reloj de filtros
    htim_hb.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;     // un cambio de periodo se aplica en el siguiente ciclo, sin cortes
    if (HAL_TIM_Base_Init(&htim_hb) != HAL_OK) {                        // aplica la configuración; si falla...
        Error_Handler();                                                // ...se detiene todo y el LED se congela
    }

    /* ---------- 4. Interrupción: primero el NVIC, luego arrancar el timer ---------- */
    HAL_NVIC_SetPriority(TIM2_IRQn, 3, 0);  // prioridad 3 (baja), subprioridad 0
    HAL_NVIC_EnableIRQ(TIM2_IRQn);          // habilita la línea de interrupción de TIM2 en el NVIC
    if (HAL_TIM_Base_Start_IT(&htim_hb) != HAL_OK) {    // arranca el timer con interrupción de actualización; si falla...
        Error_Handler();                                // ...se detiene todo
    }
}


/* Cambiar y leer el periodo  */

bool heartbeat_set_period(uint32_t toggle_ms)       // devuelve true si se aceptó el nuevo periodo
{
    if ((toggle_ms < HEARTBEAT_MIN_MS) || (toggle_ms > HEARTBEAT_MAX_MS)) {     // ¿fuera del rango permitido?
        return false;                                                           // se rechaza: el latido debe seguir visible
    }
    hb_period_ms = toggle_ms;                                                   // guarda el nuevo periodo
    __HAL_TIM_SET_AUTORELOAD(&htim_hb, (toggle_ms * (HB_TICK_HZ / 1000U)) - 1U);    // escribe el nuevo valor de recarga en el timer
    return true;                                                                // aceptado
}

uint32_t heartbeat_get_period(void)         // devuelve el periodo actual
{
    return hb_period_ms;                    // en milisegundos
}


/* Interrupción y callback de la HAL                     */

// funciones que la HAL declara como "weak": aquí se redefinen y esta versión es la que se usa
void TIM2_IRQHandler(void)                  // el hardware llama a esta función cuando TIM2 genera la interrupción
{
    HAL_TIM_IRQHandler(&htim_hb);           // la HAL revisa los flags, los limpia y llama al callback de abajo
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)     // la HAL lo llama en cada fin de periodo, de cualquier timer
{
    if (htim->Instance == HB_TIM) {                             // ¿fue el timer del heartbeat? (este callback lo comparten todos)
        HAL_GPIO_TogglePin(HB_LED_PORT, HB_LED_PIN);            // invierte el LED: encendido ↔ apagado
    }
}
