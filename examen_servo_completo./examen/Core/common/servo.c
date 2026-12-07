/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN */
/* Control del SG90 con PWM por hardware: TIM4_CH1, PB6, AF2. */

#include "stm32f4xx_hal.h"                      // HAL para GPIO, RCC y TIM
#include "servo.h"                              // funciones publicas del servo

#define SERVO_TICK_HZ      1000000U             // 1 MHz: cada cuenta del timer dura 1 us
#define SERVO_PERIODO_US   20000U               // 20 ms: frecuencia de repeticion de 50 Hz
#define SERVO_MIN_US       1000U                // pulso nominal para 0 grados
#define SERVO_MAX_US       2000U                // pulso nominal para 180 grados

static TIM_HandleTypeDef htim_servo;            // handle privado de TIM4
static uint16_t angulo_servo = 90U;             // posicion inicial ordenada
static uint8_t servo_activo = 0U;               // indica si se generan pulsos
static uint8_t servo_listo = 0U;                // solo se modifica el timer si se inicializo bien

static uint32_t servo_reloj_timer(void);
static uint16_t servo_calcular_pulso(uint16_t angulo);
static void servo_aplicar(void);

/* Inicializacion: TIM4 es de 16 bits, por eso el ARR no puede superar 65535. */
uint8_t servo_init(void)
{
    GPIO_InitTypeDef gpio = {0};                // configuracion de PB6
    TIM_OC_InitTypeDef oc = {0};                // configuracion del canal PWM
    uint32_t reloj = servo_reloj_timer();      // con nuestro reloj del sistema da 100 MHz

    if ((reloj < SERVO_TICK_HZ) || ((reloj % SERVO_TICK_HZ) != 0U) ||
        ((reloj / SERVO_TICK_HZ) > 65536U)) {  // compruebo que PSC pueda dar exactamente 1 MHz
        return 1U;
    }

    __HAL_RCC_TIM4_CLK_ENABLE();                // habilito el reloj de TIM4 (APB1)
    __HAL_RCC_GPIOB_CLK_ENABLE();               // habilito el puerto B sin tocar PB8 y PB9 del I2C

    htim_servo.Instance = TIM4;                 // uso otro timer: TIM2 queda para el LED
    htim_servo.Init.Prescaler = (reloj / SERVO_TICK_HZ) - 1U; // 100 MHz / 100 = 1 MHz; PSC = 99
    htim_servo.Init.CounterMode = TIM_COUNTERMODE_UP;         // cuenta desde cero hasta ARR
    htim_servo.Init.Period = SERVO_PERIODO_US - 1U;           // ARR = 19999, son 20000 cuentas
    htim_servo.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;  // sin division adicional del reloj de filtros
    htim_servo.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    if (HAL_TIM_PWM_Init(&htim_servo) != HAL_OK) {           // HAL prepara el timer para PWM
        return 1U;
    }

    oc.OCMode = TIM_OCMODE_PWM1;                 // salida activa mientras CNT < CCR1
    oc.Pulse = servo_calcular_pulso(angulo_servo); // comienza en 90 grados (1500 us)
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;         // el pulso activo es alto
    oc.OCFastMode = TIM_OCFAST_DISABLE;          // no necesito el modo rapido
    if (HAL_TIM_PWM_ConfigChannel(&htim_servo, &oc, TIM_CHANNEL_1) != HAL_OK) {
        return 1U;                              // la HAL habilita el preload de CCR1
    }

    gpio.Pin = GPIO_PIN_6;                       // PB6, libre en esta aplicacion
    gpio.Mode = GPIO_MODE_AF_PP;                 // el timer controla la salida push-pull
    gpio.Pull = GPIO_NOPULL;                     // no necesita pull-up ni pull-down
    gpio.Speed = GPIO_SPEED_FREQ_LOW;            // suficiente para el PWM de 50 Hz
    gpio.Alternate = GPIO_AF2_TIM4;              // conecta PB6 con TIM4_CH1
    HAL_GPIO_Init(GPIOB, &gpio);

    if (HAL_TIM_PWM_Start(&htim_servo, TIM_CHANNEL_1) != HAL_OK) {
        HAL_GPIO_DeInit(GPIOB, GPIO_PIN_6);      // si falla, dejo de usar el pin
        return 1U;
    }
    servo_listo = 1U;
    servo_activo = 1U;                           // el timer ya genera los pulsos solo, sin ISR ni DMA
    return 0U;
}

uint8_t servo_set_angulo(uint16_t angulo)
{
    if (!servo_listo || angulo > 180U) {         // no acepto valores fuera del recorrido nominal
        return 1U;
    }
    angulo_servo = angulo;                       // recuerdo la posicion incluso con PWM apagado
    servo_aplicar();                             // modifica CCR1, no ARR ni PSC
    return 0U;
}

uint8_t servo_set_activo(uint8_t activo)
{
    if (!servo_listo || activo > 1U) {
        return 1U;
    }
    servo_activo = activo;                       // 0 pone CCR1 en cero: no hay pulso alto
    servo_aplicar();                             // 1 recupera el pulso del ultimo angulo ordenado
    return 0U;
}

uint16_t servo_get_angulo(void) { return angulo_servo; }
uint8_t servo_get_activo(void) { return servo_activo; }
uint16_t servo_get_pulso(void)
{
    return servo_activo ? servo_calcular_pulso(angulo_servo) : 0U;
}

/* Funciones privadas: calculo y actualizacion del PWM. */
static uint32_t servo_reloj_timer(void)
{
    RCC_ClkInitTypeDef clk = {0};                // consulto el divisor de APB1 por medio de HAL
    uint32_t latencia;
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
    HAL_RCC_GetClockConfig(&clk, &latencia);
    // En la configuracion de este proyecto TIMPRE queda en su valor de reset.
    return (clk.APB1CLKDivider == RCC_HCLK_DIV1) ? pclk1 : (2U * pclk1);
}

static uint16_t servo_calcular_pulso(uint16_t angulo)
{
    // Interpolacion lineal de 1000 a 2000 us; sumo 90 para redondear al us mas cercano.
    return (uint16_t)(SERVO_MIN_US + (((uint32_t)angulo * (SERVO_MAX_US - SERVO_MIN_US) + 90U) / 180U));
}

static void servo_aplicar(void)
{
    // La HAL escribe CCR1; con preload el valor entra en vigor al siguiente periodo de 20 ms.
    __HAL_TIM_SET_COMPARE(&htim_servo, TIM_CHANNEL_1, servo_get_pulso());
}
