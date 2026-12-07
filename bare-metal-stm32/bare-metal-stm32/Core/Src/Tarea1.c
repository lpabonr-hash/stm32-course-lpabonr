#include "stm32f411xe.h"
#include <stdint.h>
#include "stm32f4xx.h"   /* este header ya incluye stm32f411xe.h segun el target */

/* Prototipos */
void init_gpio(void);
void init_timers(void);
void init_exti(void);
void actualizar_digitos(uint16_t valor);
void apagar_transistores(void);
void escribir_segmentos(uint8_t num);
void FSM_Display(void);

/* Variables globales (compartidas entre ISRs y main) */
volatile uint16_t contador = 0;
volatile uint8_t  digitos[4] = {0, 0, 0, 0};
volatile uint8_t  estado_display = 0;

/* Tabla de segmentos ANODO COMUN (0 = encendido, 1 = apagado)
 * orden: a b c d e f g */
const uint8_t TablaSegmentos[10][7] = {
    {0, 0, 0, 0, 0, 0, 1}, // 0
    {1, 0, 0, 1, 1, 1, 1}, // 1
    {0, 0, 1, 0, 0, 1, 0}, // 2
    {0, 0, 0, 0, 1, 1, 0}, // 3
    {1, 0, 0, 1, 1, 0, 0}, // 4
    {0, 1, 0, 0, 1, 0, 0}, // 5
    {0, 1, 0, 0, 0, 0, 0}, // 6
    {0, 0, 0, 1, 1, 1, 1}, // 7
    {0, 0, 0, 0, 0, 0, 0}, // 8
    {0, 0, 0, 0, 1, 0, 0}  // 9
};

int main(void) {
    init_gpio();
    init_timers();
    init_exti();

    actualizar_digitos(contador);

    while (1) {
        /* Todo se atiende por interrupciones */
    }
}

/* 1. GPIOS */
void init_gpio(void) {
    RCC->AHB1ENR |= (RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN |
                     RCC_AHB1ENR_GPIOCEN | RCC_AHB1ENR_GPIODEN | RCC_AHB1ENR_GPIOHEN);

    /* LED de estado PH1 -> salida */
    GPIOH->MODER &= ~(GPIO_MODER_MODE1);
    GPIOH->MODER |=  (GPIO_MODER_MODE1_0);

    /* Digitos (PNP): PA12 PA5 PA6 */
    GPIOA->MODER &= ~(GPIO_MODER_MODE12 | GPIO_MODER_MODE5 | GPIO_MODER_MODE6);
    GPIOA->MODER |=  (GPIO_MODER_MODE12_0 | GPIO_MODER_MODE5_0 | GPIO_MODER_MODE6_0);

    /* DIG4: PB7 */
    GPIOB->MODER &= ~(GPIO_MODER_MODE7);
    GPIOB->MODER |=  (GPIO_MODER_MODE7_0);

    /* Segmentos en puerto C: PC5 PC6 PC8 PC10 PC11 PC12 */
    GPIOC->MODER &= ~(GPIO_MODER_MODE5 | GPIO_MODER_MODE6 | GPIO_MODER_MODE8 |
                      GPIO_MODER_MODE10 | GPIO_MODER_MODE11 | GPIO_MODER_MODE12);
    GPIOC->MODER |=  (GPIO_MODER_MODE5_0 | GPIO_MODER_MODE6_0 | GPIO_MODER_MODE8_0 |
                      GPIO_MODER_MODE10_0 | GPIO_MODER_MODE11_0 | GPIO_MODER_MODE12_0);

    /* Segmento G: PD2 */
    GPIOD->MODER &= ~(GPIO_MODER_MODE2);
    GPIOD->MODER |=  (GPIO_MODER_MODE2_0);

    // Habilitar Pull-Up en PA0 y PC2
    GPIOA->MODER &= ~GPIO_MODER_MODE0;
    GPIOA->PUPDR &= ~GPIO_PUPDR_PUPD0;
    GPIOA->PUPDR |=  GPIO_PUPDR_PUPD0_1; // Pull-Down

    GPIOC->MODER &= ~GPIO_MODER_MODE2;
    GPIOC->PUPDR &= ~GPIO_PUPDR_PUPD2;
    GPIOC->PUPDR |=  GPIO_PUPDR_PUPD2_0; // Pull-up


    apagar_transistores();
}

/* 2. TIMERS (TIM2 refresco, TIM11 blinky)
 * Secuencia anti-ISR-espuria:
 *   PSC/ARR -> EGR=UG (carga PSC) -> limpiar SR -> DIER -> limpiar pending NVIC
 *   -> habilitar NVIC -> CEN al final.  Asi el NVIC NO entra a una ISR con una
 *   bandera UIF que quedo colgada durante la configuracion. */
void init_timers(void) {
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    RCC->APB2ENR |= RCC_APB2ENR_TIM11EN;

    /* TIM2: 16 MHz/16000 = 1 kHz ; (3) -> 3 ms */
    TIM2->CR1  = 0;
    TIM2->PSC  = 16000 - 1;
    TIM2->ARR  = 3 - 1;
    TIM2->CNT  = 0;
    TIM2->EGR  = TIM_EGR_UG;      /* carga PSC y genera UIF */
    TIM2->SR   = 0;               /* limpia la UIF generada por UG */
    TIM2->DIER = TIM_DIER_UIE;

    /* TIM11: 16 MHz/16000 = 1 kHz ; (500) -> 500 ms */
    TIM11->CR1  = 0;
    TIM11->PSC  = 16000 - 1;
    TIM11->ARR  = 500 - 1;
    TIM11->CNT  = 0;
    TIM11->EGR  = TIM_EGR_UG;
    TIM11->SR   = 0;
    TIM11->DIER = TIM_DIER_UIE;

    /* Prioridades (menor numero = mas prioridad). El refresco del display por
       encima del blinky. */
    NVIC_SetPriority(TIM2_IRQn, 1);
    NVIC_SetPriority(TIM1_TRG_COM_TIM11_IRQn, 2);

    NVIC_ClearPendingIRQ(TIM2_IRQn);
    NVIC_ClearPendingIRQ(TIM1_TRG_COM_TIM11_IRQn);
    NVIC_EnableIRQ(TIM2_IRQn);
    NVIC_EnableIRQ(TIM1_TRG_COM_TIM11_IRQn);

    /* Arrancar al final */
    TIM2->CR1  |= TIM_CR1_CEN;
    TIM11->CR1 |= TIM_CR1_CEN;
}

/* 3. EXTI (PA0 subida -> incrementa ; PC2 bajada -> decrementa) */
void init_exti(void) {
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;

    /* Mapear PA0->EXTI0 (puerto A = 0) y PC2->EXTI2 (puerto C) */
    SYSCFG->EXTICR[0] &= ~(SYSCFG_EXTICR1_EXTI0 | SYSCFG_EXTICR1_EXTI2);
    SYSCFG->EXTICR[0] |=  (SYSCFG_EXTICR1_EXTI0_PA | SYSCFG_EXTICR1_EXTI2_PC);

    /* Flancos */
    EXTI->RTSR |=  EXTI_RTSR_TR0;   /* PA0 subida */
    EXTI->FTSR &= ~EXTI_FTSR_TR0;
    EXTI->FTSR |=  EXTI_FTSR_TR2;   /* PC2 bajada */
    EXTI->RTSR &= ~EXTI_RTSR_TR2;

    /* Limpiar banderas latentes ANTES de desenmascarar y habilitar NVIC */
    EXTI->PR = (EXTI_PR_PR0 | EXTI_PR_PR2);

    EXTI->IMR |= (EXTI_IMR_IM0 | EXTI_IMR_IM2);

    NVIC_SetPriority(EXTI0_IRQn, 3);
    NVIC_SetPriority(EXTI2_IRQn, 3);
    NVIC_ClearPendingIRQ(EXTI0_IRQn);
    NVIC_ClearPendingIRQ(EXTI2_IRQn);
    NVIC_EnableIRQ(EXTI0_IRQn);
    NVIC_EnableIRQ(EXTI2_IRQn);
}

/* 4. AUXILIARES */
void actualizar_digitos(uint16_t valor) {
    digitos[0] = (valor / 1000) % 10;
    digitos[1] = (valor / 100)  % 10;
    digitos[2] = (valor / 10)   % 10;
    digitos[3] =  valor         % 10;
}

void apagar_transistores(void) {
    /* PNP en corte: bases en ALTO (PA12, PA5, PA6, PB7) */
    GPIOA->BSRR = (GPIO_BSRR_BS12 | GPIO_BSRR_BS5 | GPIO_BSRR_BS6);
    GPIOB->BSRR = GPIO_BSRR_BS7;
}

void escribir_segmentos(uint8_t num) {
    if (TablaSegmentos[num][0]) GPIOC->BSRR = GPIO_BSRR_BS5;  else GPIOC->BSRR = GPIO_BSRR_BR5;
    if (TablaSegmentos[num][1]) GPIOC->BSRR = GPIO_BSRR_BS6;  else GPIOC->BSRR = GPIO_BSRR_BR6;
    if (TablaSegmentos[num][2]) GPIOC->BSRR = GPIO_BSRR_BS10; else GPIOC->BSRR = GPIO_BSRR_BR10;
    if (TablaSegmentos[num][3]) GPIOC->BSRR = GPIO_BSRR_BS12; else GPIOC->BSRR = GPIO_BSRR_BR12;
    if (TablaSegmentos[num][4]) GPIOC->BSRR = GPIO_BSRR_BS11; else GPIOC->BSRR = GPIO_BSRR_BR11;
    if (TablaSegmentos[num][5]) GPIOC->BSRR = GPIO_BSRR_BS8;  else GPIOC->BSRR = GPIO_BSRR_BR8;
    if (TablaSegmentos[num][6]) GPIOD->BSRR = GPIO_BSRR_BS2;  else GPIOD->BSRR = GPIO_BSRR_BR2;
}

void FSM_Display(void) {
    apagar_transistores();   /* anti-fantasma entre digitos */
    switch (estado_display) {
        case 0:
            escribir_segmentos(digitos[0]);
            GPIOA->BSRR = GPIO_BSRR_BR12;   /* DIG1 PA12 LOW */
            estado_display = 1;
            break;
        case 1:
            escribir_segmentos(digitos[1]);
            GPIOA->BSRR = GPIO_BSRR_BR5;    /* DIG2 PA5 LOW */
            estado_display = 2;
            break;
        case 2:
            escribir_segmentos(digitos[2]);
            GPIOA->BSRR = GPIO_BSRR_BR6;    /* DIG3 PA6 LOW */
            estado_display = 3;
            break;
        case 3:
            escribir_segmentos(digitos[3]);
            GPIOB->BSRR = GPIO_BSRR_BR7;    /* DIG4 PB7 LOW */
            estado_display = 0;
            break;
    }
}

/* 5. ISRs */
void EXTI0_IRQHandler(void) {        /* PA0: incrementar */
    if (EXTI->PR & EXTI_PR_PR0) {
        EXTI->PR = EXTI_PR_PR0;      /* limpiar (escribir 1) */
        (void)EXTI->PR;              /* flush del bus */
        contador = (contador >= 9999) ? 0 : contador + 1;
        actualizar_digitos(contador);
    }
}

void EXTI2_IRQHandler(void) {        /* PC2: decrementar */
    if (EXTI->PR & EXTI_PR_PR2) {
        EXTI->PR = EXTI_PR_PR2;
        (void)EXTI->PR;
        contador = (contador == 0) ? 9999 : contador - 1;
        actualizar_digitos(contador);
    }
}

void TIM2_IRQHandler(void) {         /* refresco display cada 3 ms */
    if (TIM2->SR & TIM_SR_UIF) {
        TIM2->SR = ~TIM_SR_UIF;      /* limpiar UIF (rc_w0) */
        FSM_Display();
    }
}

void TIM1_TRG_COM_TIM11_IRQHandler(void) {   /* blinky PH1 cada 500 ms */
    if (TIM11->SR & TIM_SR_UIF) {
        TIM11->SR = ~TIM_SR_UIF;
        GPIOH->ODR ^= (1U << 1);     /* toggle PH1 (sin depender de macro ODR) */
    }
}
