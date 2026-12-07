/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/* TIM3 channel 1 on PA6 (Arduino D12), 1 kHz, duty 0..100 % */ // Módulo de salida PWM de 1 kHz en PA6 usando TIM3 canal 1
#include "stm32f4xx_hal.h" // Incluye los drivers HAL y definiciones de registros del STM32F4
#include "pwm.h" // Incluye la interfaz pública del módulo PWM
#include "system.h" // Incluye Error_Handler() para detener el sistema ante fallos de HAL

#define PWM_TICK_HZ 1000000U // Frecuencia del contador del temporizador: 1 MHz (1 tick = 1 us)
#define PWM_PERIOD_TICKS 1000U // Cantidad de ticks por período: 1000 ticks = 1 ms (1 kHz)

static TIM_HandleTypeDef htim_pwm; // Manejador estático del temporizador TIM3 usado para el PWM
static bool pwm_started = false; // Indica si pwm_init() ya configuró e inició la salida PWM
static uint32_t pwm_duty = 0U; // Guarda el último porcentaje de ciclo útil configurado (0..100)

static uint32_t pwm_timer_clock_hz(void); // Declara la función que calcula la frecuencia real de reloj de TIM3

/* Configures TIM3 channel 1 as a 1 kHz PWM output on PA6 and starts it at 0%.
   Same order as every peripheral: clocks, pin, timer, channel, start. */ // Inicializa el hardware PWM en orden: relojes, pin, timer, canal y arranque
void pwm_init(void) // Configura TIM3 canal 1 para generar 1 kHz en PA6 arrancando en 0 %
{
    GPIO_InitTypeDef gpio = {0}; // Estructura de configuración GPIO inicializada a cero
    TIM_OC_InitTypeDef channel = {0}; // Estructura de configuración del canal de comparación inicializada a cero

    /* 1. Clocks: GPIOA for the pin, TIM3 for the timer */ // Habilita los relojes antes de escribir registros
    __HAL_RCC_GPIOA_CLK_ENABLE(); // Enciende el reloj del puerto GPIOA
    __HAL_RCC_TIM3_CLK_ENABLE(); // Enciende el reloj del temporizador TIM3 en APB1

    /* 2. Pin: PA6 handed to TIM3 channel 1 through AF2 */ // Configura PA6 en función alternativa AF2 (TIM3_CH1)
    gpio.Pin = GPIO_PIN_6; // Selecciona el pin PA6 (Arduino pin D12)
    gpio.Mode = GPIO_MODE_AF_PP; // Modo función alternativa push-pull
    gpio.Pull = GPIO_NOPULL; // Sin resistencia de pull-up ni pull-down
    gpio.Speed = GPIO_SPEED_FREQ_LOW; // Velocidad baja suficiente para 1 kHz
    gpio.Alternate = GPIO_AF2_TIM3; // Asigna la función alternativa 2 (TIM3)
    HAL_GPIO_Init(GPIOA, &gpio); // Aplica la configuración al pin PA6

    /* 3. Time base: count at 1 MHz up to 999, so one period lasts 1 ms */ // Configura la base de tiempo: 1 MHz y período de 1000 ticks (1 ms)
    htim_pwm.Instance = TIM3; // Selecciona el periférico TIM3
    htim_pwm.Init.Prescaler = (pwm_timer_clock_hz() / PWM_TICK_HZ) - 1U; // Calcula el preescalador para que el contador avance a 1 MHz
    htim_pwm.Init.CounterMode = TIM_COUNTERMODE_UP; // Cuenta de forma ascendente desde 0 hasta Period
    htim_pwm.Init.Period = PWM_PERIOD_TICKS - 1U; // Fija la auto-recarga en 999 para obtener 1000 ticks por ciclo (1 kHz)
    htim_pwm.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1; // Sin división adicional de reloj
    htim_pwm.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE; // Habilita precarga en el registro de auto-recarga
    if (HAL_TIM_PWM_Init(&htim_pwm) != HAL_OK) { // Inicializa TIM3 en modo PWM y verifica el retorno
        Error_Handler(); // Detiene la ejecución si falla HAL_TIM_PWM_Init()
    }

    /* 4. Channel 1: output high while the counter is below the compare value */ // Configura el canal 1 en modo PWM1 activo en alto
    channel.OCMode = TIM_OCMODE_PWM1; // Mantiene la salida activa mientras el contador sea menor que el valor de comparación
    channel.Pulse = 0U; // Valor inicial de comparación en 0 (0 % de ciclo útil)
    channel.OCPolarity = TIM_OCPOLARITY_HIGH; // Nivel alto cuando el canal está activo
    channel.OCFastMode = TIM_OCFAST_DISABLE; // Deshabilita el modo rápido de comparación
    if (HAL_TIM_PWM_ConfigChannel(&htim_pwm, &channel, TIM_CHANNEL_1) != HAL_OK) { // Configura el canal 1 de TIM3
        Error_Handler(); // Detiene la ejecución si falla la configuración del canal
    }

    /* 5. Start: no interrupt is needed, the timer drives the pin by itself */ // Arranca el PWM en el canal 1 sin necesitar interrupciones
    if (HAL_TIM_PWM_Start(&htim_pwm, TIM_CHANNEL_1) != HAL_OK) { // Inicia la salida PWM por hardware en PA6
        Error_Handler(); // Detiene la ejecución si falla HAL_TIM_PWM_Start()
    }

    pwm_started = true; // Marca que el módulo PWM está inicializado y listo para usarse
}

/* Changes the duty cycle. Returns false if the value is out of range or the
   output was never started (pwm_init() not called in this application). */ // Ajusta el ciclo útil en porcentaje (0..100) si el PWM fue iniciado
bool pwm_set_duty(uint32_t percent) // Actualiza el registro de comparación según el porcentaje solicitado
{
    if ((!pwm_started) || (percent > 100U)) { // Rechaza si pwm_init() no se llamó o si percent excede 100
        return false; // Devuelve false indicando que no se aplicó el cambio
    }

    pwm_duty = percent; // Guarda el nuevo porcentaje de ciclo útil
    __HAL_TIM_SET_COMPARE(&htim_pwm, TIM_CHANNEL_1, percent * (PWM_PERIOD_TICKS / 100U)); // Escribe percent * 10 en el registro de comparación
    return true; // Devuelve true indicando que el ciclo útil se actualizó
}

/* Returns the duty cycle last set, in percent. */ // Devuelve el último valor de ciclo útil configurado
uint32_t pwm_get_duty(void) // Consulta el porcentaje actual guardado en pwm_duty
{
    return pwm_duty; // Retorna pwm_duty (0..100)
}


static uint32_t pwm_timer_clock_hz(void) // Determina el reloj efectivo del temporizador según el divisor APB1
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq(); // Obtiene la frecuencia actual del bus APB1 en Hz
    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) { // Revisa si el prescaler de APB1 es 1
        return pclk1; // Si el prescaler es 1, el reloj de TIM3 coincide con PCLK1
    }
    return 2U * pclk1; // Si el prescaler de APB1 no es 1, el reloj de TIM3 es el doble de PCLK1
}