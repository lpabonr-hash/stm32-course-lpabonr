/***************************************************************************************************
 * UNIVERSIDAD NACIONAL DE COLOMBIA - SEDE MEDELLÍN
 * TALLER V (2.0) - 2DO SEMESTRE - 2026
 *
 * TAREA #1: SISTEMA DE CONTEO MEDIANTE GPIO, TIMERS Y EXTI (BARE-METAL / CMSIS)
 * PROFESOR: Nerio Andres Montoya Giraldo, PhD. (namontoy@unal.edu.co)
 * AUTOR: Luis Camilo Pabon Rodriguez / 1007528758
 * 
 * =================================================================================================
 * 1. DESCRIPCIÓN DEL EQUIPO Y SISTEMA IMPLEMENTADO
 * =================================================================================================
 * El presente sistema constituye un contador de objetos/eventos bidireccional (0 a 9999) desarrollado
 * para el microcontrolador STM32F411RE (ARM Cortex-M4) en nivel de registro puro (Bare-Metal) con CMSIS.
 *
 * Módulos Integrados y Funcionamiento:
 * 1. LED de Estado (Blinky): Ubicado en PH1, conmutado periódicamente cada 500 ms mediante la
 *    interrupción del temporizador TIM11. Permite verificar que el procesador se encuentra ejecutando
 *    el bucle principal sin bloqueos.
 * 2. Display de 7 Segmentos (4 Dígitos, Ánodo Común): Controlado mediante multiplexación FSM
 *    gobernada por el temporizador TIM2 a una frecuencia de refresco de ~333 Hz (período de 3 ms por
 *    dígito). Aplica la técnica de Persistencia de la Visión (POV) con una etapa intermedia de apagado 
 *    total de transistores PNP para erradicar el efecto "fantasma" (ghosting).
 * 3. Sensado por Fotocompuertas (EXTI): 
 *    - Fotocompuerta 1 (PA0): Configurada con la línea EXTI0 sensible a flancos de SUBIDA (Rising Edge).
 *      Incrementa el contador global en +1 unidad por cada evento.
 *    - Fotocompuerta 2 (PC2): Configurada con la línea EXTI2 sensible a flancos de BAJADA (Falling Edge).
 *      Decrementa el contador global en -1 unidad por cada evento.
 *
 * =================================================================================================
 * 2. RECURSOS DE HARDWARE Y MAPEO DE PINES
 * =================================================================================================
 * - Microcontrolador: STM32F411RE NUCLEO-64 (Frecuencia base HSI = 16 MHz).
 * - LED de Estado:
 *     * PH1 -> Salida Push-Pull (Conmutación por TIM11 ISR).
 * - Control de Dígitos (Transistores PNP - Ánodo Común):
 *     * PA12 -> DIG1 (Miles / Dígito 0)  [Lógica Activa en BAJO / LOW]
 *     * PA5  -> DIG2 (Cientas / Dígito 1) [Lógica Activa en BAJO / LOW]
 *     * PA6  -> DIG3 (Decenas / Dígito 2) [Lógica Activa en BAJO / LOW]
 *     * PB7  -> DIG4 (Unidades / Dígito 3)[Lógica Activa en BAJO / LOW]
 * - Control de Segmentos (Cátodos):
 *     * PC5  -> Segmento 'a'             * PC11 -> Segmento 'e'
 *     * PC6  -> Segmento 'b'             * PC8  -> Segmento 'f'
 *     * PC10 -> Segmento 'c'             * PD2  -> Segmento 'g'
 *     * PC12 -> Segmento 'd'
 * - Sensado de Fotocompuertas (Entradas Digitales / EXTI):
 *     * PA0  -> Entrada EXTI0 (Sensor de Incremento - Flanco Subida).
 *     * PC2  -> Entrada EXTI2 (Sensor de Decremento - Flanco Bajada).
 *     * Nota: Acondicionadas externamente con resistencias Pull-Down/Pull-Up físicas.
 *
 * =================================================================================================
 * 3. ARQUITECTURA DE INTERRUPCIONES (4 VECTORES ACTIVOS Y PRIORIDADES)
 * =================================================================================================
 *  Vector NVIC                        | Prioridad | Función Asociada
 *  ------------------------------------------------------------------------------------------------
 *  1. TIM2_IRQn                       |     1     | Refresco FSM del Display 7 Segmentos (3 ms)
 *  2. TIM1_TRG_COM_TIM11_IRQn         |     2     | Blinky del LED de Estado PH1 (500 ms)
 *  3. EXTI0_IRQn                      |     3     | Captura de Flanco de Subida en PA0 (Conteo +1)
 *  4. EXTI2_IRQn                      |     3     | Captura de Flanco de Bajada en PC2 (Conteo -1)
 *
 ***************************************************************************************************/

#include "stm32f411xe.h"
#include <stdint.h>
#include "stm32f4xx.h"

/* =================================================================================================
 * PROTOTIPOS DE FUNCIONES
 * ================================================================================================= */
void init_gpio(void);
void init_timers(void);
void init_exti(void);
void actualizar_digitos(uint16_t valor);
void apagar_transistores(void);
void escribir_segmentos(uint8_t num);
void FSM_Display(void);

/* =================================================================================================
 * VARIABLES GLOBALES COMPARTIDAS (Calificadas como 'volatile' por acceso en ISR)
 * ================================================================================================= */
volatile uint16_t contador = 0;             /* Almacena el valor actual del conteo (0 - 9999) */
volatile uint8_t  digitos[4] = {0, 0, 0, 0};  /* Descomposición en BCD: [Miles, Cientos, Decenas, Unidades] */
volatile uint8_t  estado_display = 0;         /* Estado de la Máquina de Estados Finita (FSM) del Display (0-3) */

/* =================================================================================================
 * TABLA DE MAPPING DE SEGMENTOS PARA DISPLAY ÁNODO COMÚN
 * Vector de orden estricto: {a, b, c, d, e, f, g}
 * Dado que el display es de Ánodo Común:
 *   0 = Segmento ENCENDIDO (Conecta a GND)
 *   1 = Segmento APAGADO (Abre circuito / Nivel Alto)
 * ================================================================================================= */
const uint8_t TablaSegmentos[10][7] = {
    {0, 0, 0, 0, 0, 0, 1}, /* 0 */
    {1, 0, 0, 1, 1, 1, 1}, /* 1 */
    {0, 0, 1, 0, 0, 1, 0}, /* 2 */
    {0, 0, 0, 0, 1, 1, 0}, /* 3 */
    {1, 0, 0, 1, 1, 0, 0}, /* 4 */
    {0, 1, 0, 0, 1, 0, 0}, /* 5 */
    {0, 1, 0, 0, 0, 0, 0}, /* 6 */
    {0, 0, 0, 1, 1, 1, 1}, /* 7 */
    {0, 0, 0, 0, 0, 0, 0}, /* 8 */
    {0, 0, 0, 0, 1, 0, 0}  /* 9 */
};

/* =================================================================================================
 * FUNCIÓN PRINCIPAL (main)
 * ================================================================================================= */
int main(void) {
    /* Inicialización de periféricos bare-metal */
    init_gpio();
    init_timers();
    init_exti();

    /* Carga inicial del contador en la matriz BCD */
    actualizar_digitos(contador);

    /* Bucle principal: Toda la lógica de control es asíncrona y atiende por interrupciones */
    while (1) {
        /* CPU en reposo esperando eventos de TIMERS y EXTI */
    }
}

/* =================================================================================================
 * 1. CONFIGURACIÓN DE PUERTOS E INTERFACES GPIO (init_gpio)
 * Explica y configura la dirección (MODER), la activación de reloj (AHB1ENR) y
 * la gestión de resistencias internas (PUPDR) para los pines involucrados.
 * ================================================================================================= */
void init_gpio(void) {
    /* 1.1. Activación de Relojes de Bus AHB1 para los Puertos A, B, C, D y H */
    RCC->AHB1ENR |= (RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN |
                     RCC_AHB1ENR_GPIOCEN | RCC_AHB1ENR_GPIODEN | RCC_AHB1ENR_GPIOHEN);

    /* 1.2. Configuración del LED de Estado en PH1 -> Salida General (MODER1 = 01) */
    GPIOH->MODER &= ~(GPIO_MODER_MODE1);
    GPIOH->MODER |=  (GPIO_MODER_MODE1_0);

    /* 1.3. Configuración de Transistores de Selección de Dígito (PNP) -> Salidas Digitales
     * PA12 (DIG1), PA5 (DIG2), PA6 (DIG3) -> MODERx = 01 */
    GPIOA->MODER &= ~(GPIO_MODER_MODE12 | GPIO_MODER_MODE5 | GPIO_MODER_MODE6);
    GPIOA->MODER |=  (GPIO_MODER_MODE12_0 | GPIO_MODER_MODE5_0 | GPIO_MODER_MODE6_0);

    /* PB7 (DIG4) -> MODER7 = 01 */
    GPIOB->MODER &= ~(GPIO_MODER_MODE7);
    GPIOB->MODER |=  (GPIO_MODER_MODE7_0);

    /* 1.4. Configuración de Bus de Segmentos en el Puerto C -> Salidas Digitales
     * PC5 (a), PC6 (b), PC10 (c), PC12 (d), PC11 (e), PC8 (f) -> MODERx = 01 */
    GPIOC->MODER &= ~(GPIO_MODER_MODE5 | GPIO_MODER_MODE6 | GPIO_MODER_MODE8 |
                      GPIO_MODER_MODE10 | GPIO_MODER_MODE11 | GPIO_MODER_MODE12);
    GPIOC->MODER |=  (GPIO_MODER_MODE5_0 | GPIO_MODER_MODE6_0 | GPIO_MODER_MODE8_0 |
                      GPIO_MODER_MODE10_0 | GPIO_MODER_MODE11_0 | GPIO_MODER_MODE12_0);

    /* 1.5. Configuración de Segmento 'g' en PD2 -> Salida Digital (MODER2 = 01) */
    GPIOD->MODER &= ~(GPIO_MODER_MODE2);
    GPIOD->MODER |=  (GPIO_MODER_MODE2_0);

    /* 1.6. Configuración de Pines de Entradas para Sensado (PA0 y PC2)
     * Se configuran como entradas en modo Flotante (MODER = 00, PUPDR = 00), 
     * confiando el estado eléctrico a las resistencias físicas externas del montaje. */
    GPIOA->MODER &= ~GPIO_MODER_MODE0;
    GPIOA->PUPDR &= ~GPIO_PUPDR_PUPD0;

    GPIOC->MODER &= ~GPIO_MODER_MODE2;
    GPIOC->PUPDR &= ~GPIO_PUPDR_PUPD2;

    /* Apagado de seguridad inicial en transistores de dígitos */
    apagar_transistores();
}

/* =================================================================================================
 * 2. CONFIGURACIÓN DE TIMERS (init_timers)
 * Configuración de TIM2 (Multiplexado) y TIM11 (Blinky).
 * Aplica la secuencia segura "anti-ISR-espuria":
 * Configura Prescaler/ARR -> Genera Update Event (EGR=UG) para actualizar registros sombra ->
 * Limpia bandera SR -> Habilita DIER -> Limpia pendientes NVIC -> Habilita NVIC -> Enciende Timer (CEN).
 * ================================================================================================= */
void init_timers(void) {
    /* 2.1. Habilitación de Relojes de Periféricos en Buses APB1 y APB2 */
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;   /* TIM2 en APB1 (16 MHz) */
    RCC->APB2ENR |= RCC_APB2ENR_TIM11EN;  /* TIM11 en APB2 (16 MHz) */

    /* ---------------------------------------------------------------------------------------------
     * TIM2: Temporizador del Refresco del Display (Período = 3 ms)
     * Frecuencia de conteo = 16 MHz / Prescaler(16000) = 1 kHz (Tick de 1 ms).
     * Auto-Reload Value (ARR) = 3 - 1 = 2 (Dispara la ISR cada 3 ms).
     * --------------------------------------------------------------------------------------------- */
    TIM2->CR1  = 0;
    TIM2->PSC  = 16000 - 1;       /* Frecuencia de reloj interna dividida a 1 kHz */
    TIM2->ARR  = 3 - 1;           /* Período de 3 ms por estado de la FSM */
    TIM2->CNT  = 0;
    TIM2->EGR  = TIM_EGR_UG;      /* Forzado de evento de actualización para cargar el Prescaler */
    TIM2->SR   = 0;               /* Limpieza de la bandera UIF generada por el bit UG */
    TIM2->DIER = TIM_DIER_UIE;    /* Habilitación de Interrupción por Desbordamiento (Update Interrupt) */

    /* ---------------------------------------------------------------------------------------------
     * TIM11: Temporizador del LED de Estado / Blinky (Período = 500 ms)
     * Frecuencia de conteo = 16 MHz / Prescaler(16000) = 1 kHz (Tick de 1 ms).
     * Auto-Reload Value (ARR) = 500 - 1 = 499 (Dispara la ISR cada 500 ms -> Frecuencia = 1 Hz).
     * --------------------------------------------------------------------------------------------- */
    TIM11->CR1  = 0;
    TIM11->PSC  = 16000 - 1;
    TIM11->ARR  = 500 - 1;
    TIM11->CNT  = 0;
    TIM11->EGR  = TIM_EGR_UG;
    TIM11->SR   = 0;
    TIM11->DIER = TIM_DIER_UIE;

    /* 2.2. Configuración de Prioridades de Interrupción en el Controlador NVIC
     * Menor valor numérico representa mayor prioridad biológica de atención en la CPU. */
    NVIC_SetPriority(TIM2_IRQn, 1);               /* Prioridad 1: Refresco prioritario del Display */
    NVIC_SetPriority(TIM1_TRG_COM_TIM11_IRQn, 2); /* Prioridad 2: Tarea secundaria de Blinky */

    /* 2.3. Limpieza preventivamente banderas pendientes en el NVIC y Habilitación de Vectores */
    NVIC_ClearPendingIRQ(TIM2_IRQn);
    NVIC_ClearPendingIRQ(TIM1_TRG_COM_TIM11_IRQn);
    NVIC_EnableIRQ(TIM2_IRQn);
    NVIC_EnableIRQ(TIM1_TRG_COM_TIM11_IRQn);

    /* 2.4. Encendido de los contadores de los timers */
    TIM2->CR1  |= TIM_CR1_CEN;
    TIM11->CR1 |= TIM_CR1_CEN;
}

/* =================================================================================================
 * 3. CONFIGURACIÓN DE INTERRUPCIONES EXTERNAS (init_exti)
 * Mapeo de lineas EXTI a pines GPIO a través del registro multiplexor SYSCFG->EXTICR,
 * selección de flancos de disparo y desenmascaramiento en el NVIC.
 * ================================================================================================= */
void init_exti(void) {
    /* 3.1. Habilitar reloj del multiplexor del sistema (SYSCFG) en APB2 */
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;

    /* 3.2. Asignar líneas EXTI en SYSCFG_EXTICR1 (EXTICR[0])
     * EXTI0 -> Mapeado al Puerto A (PA0) -> 0x0 en bits [3:0]
     * EXTI2 -> Mapeado al Puerto C (PC2) -> 0x2 en bits [11:8] */
    SYSCFG->EXTICR[0] &= ~(SYSCFG_EXTICR1_EXTI0 | SYSCFG_EXTICR1_EXTI2);
    SYSCFG->EXTICR[0] |=  (SYSCFG_EXTICR1_EXTI0_PA | SYSCFG_EXTICR1_EXTI2_PC);

    /* 3.3. Configuración de Detección de Flancos
     * PA0 (EXTI0): Sensible a Flanco de SUBIDA (Rising Edge - RTSR) */
    EXTI->RTSR |=  EXTI_RTSR_TR0;
    EXTI->FTSR &= ~EXTI_FTSR_TR0;

    /* PC2 (EXTI2): Sensible a Flanco de BAJADA (Falling Edge - FTSR) */
    EXTI->FTSR |=  EXTI_FTSR_TR2;
    EXTI->RTSR &= ~EXTI_RTSR_TR2;

    /* 3.4. Limpieza de Banderas Latentes (Write 1 to Clear en EXTI->PR)
     * Importante: Se utiliza asignación directa '=' para no reescribir '1's indeseados. */
    EXTI->PR = (EXTI_PR_PR0 | EXTI_PR_PR2);

    /* 3.5. Desenmascaramiento de líneas en el registro Interrupt Mask (IMR) */
    EXTI->IMR |= (EXTI_IMR_IM0 | EXTI_IMR_IM2);

    /* 3.6. Configuración de Prioridad y Habilitación en el NVIC */
    NVIC_SetPriority(EXTI0_IRQn, 3);
    NVIC_SetPriority(EXTI2_IRQn, 3);
    NVIC_ClearPendingIRQ(EXTI0_IRQn);
    NVIC_ClearPendingIRQ(EXTI2_IRQn);
    NVIC_EnableIRQ(EXTI0_IRQn);
    NVIC_EnableIRQ(EXTI2_IRQn);
}

/* =================================================================================================
 * 4. FUNCIONES AUXILIARES Y DE CONTROL DEL DISPLAY
 * ================================================================================================= */

/* 4.1. Descomposición en dígitos BCD de la variable entera 'valor' */
void actualizar_digitos(uint16_t valor) {
    digitos[0] = (valor / 1000) % 10; /* Dígito de Miles */
    digitos[1] = (valor / 100)  % 10; /* Dígito de Cientos */
    digitos[2] = (valor / 10)   % 10; /* Dígito de Decenas */
    digitos[3] =  valor         % 10; /* Dígito de Unidades */
}

/* 4.2. Apagado total de Transistores PNP (Puesta a HIGH de bases para evitar fantasma) */
void apagar_transistores(void) {
    GPIOA->BSRR = (GPIO_BSRR_BS12 | GPIO_BSRR_BS5 | GPIO_BSRR_BS6);
    GPIOB->BSRR = GPIO_BSRR_BS7;
}

/* 4.3. Escritura del patrón de segmentos para un dígito 'num' (0-9) en los registros BSRR */
void escribir_segmentos(uint8_t num) {
    /* Segmento A (PC5)  */ if (TablaSegmentos[num][0]) GPIOC->BSRR = GPIO_BSRR_BS5;  else GPIOC->BSRR = GPIO_BSRR_BR5;
    /* Segmento B (PC6)  */ if (TablaSegmentos[num][1]) GPIOC->BSRR = GPIO_BSRR_BS6;  else GPIOC->BSRR = GPIO_BSRR_BR6;
    /* Segmento C (PC10) */ if (TablaSegmentos[num][2]) GPIOC->BSRR = GPIO_BSRR_BS10; else GPIOC->BSRR = GPIO_BSRR_BR10;
    /* Segmento D (PC12) */ if (TablaSegmentos[num][3]) GPIOC->BSRR = GPIO_BSRR_BS12; else GPIOC->BSRR = GPIO_BSRR_BR12;
    /* Segmento E (PC11) */ if (TablaSegmentos[num][4]) GPIOC->BSRR = GPIO_BSRR_BS11; else GPIOC->BSRR = GPIO_BSRR_BR11;
    /* Segmento F (PC8)  */ if (TablaSegmentos[num][5]) GPIOC->BSRR = GPIO_BSRR_BS8;  else GPIOC->BSRR = GPIO_BSRR_BR8;
    /* Segmento G (PD2)  */ if (TablaSegmentos[num][6]) GPIOD->BSRR = GPIO_BSRR_BS2;  else GPIOD->BSRR = GPIO_BSRR_BR2;
}

/* 4.4. Máquina de Estados Finita (FSM) de multiplexación del Display por Persistencia de Visión */
void FSM_Display(void) {
    apagar_transistores();   /* Paso Crítico Anti-Fantasma: Desactiva los 4 transistores antes del cambio */

    switch (estado_display) {
        case 0:
            escribir_segmentos(digitos[0]); /* Carga patrón de Miles */
            GPIOA->BSRR = GPIO_BSRR_BR12;   /* Enciende DIG1 (PA12 = LOW) */
            estado_display = 1;
            break;

        case 1:
            escribir_segmentos(digitos[1]); /* Carga patrón de Cientos */
            GPIOA->BSRR = GPIO_BSRR_BR5;    /* Enciende DIG2 (PA5 = LOW) */
            estado_display = 2;
            break;

        case 2:
            escribir_segmentos(digitos[2]); /* Carga patrón de Decenas */
            GPIOA->BSRR = GPIO_BSRR_BR6;    /* Enciende DIG3 (PA6 = LOW) */
            estado_display = 3;
            break;

        case 3:
            escribir_segmentos(digitos[3]); /* Carga patrón de Unidades */
            GPIOB->BSRR = GPIO_BSRR_BR7;    /* Enciende DIG4 (PB7 = LOW) */
            estado_display = 0;
            break;
    }
}

/* =================================================================================================
 * 5. RUTINAS DE SERVICIO DE INTERRUPCIÓN (ISRs)
 * ================================================================================================= */

/* 5.1. ISR de EXTI0 (PA0 - Fotocompuerta 1): Incrementa la variable contador en +1 */
void EXTI0_IRQHandler(void) {
    if (EXTI->PR & EXTI_PR_PR0) {
        EXTI->PR = EXTI_PR_PR0;      /* Limpieza mediante escritura directa de '1' (W1TC) */
        (void)EXTI->PR;              /* Lectura de paso para garantizar el vaciado del bus AHB/APB */

        contador = (contador >= 9999) ? 0 : contador + 1;
        actualizar_digitos(contador);
    }
}

/* 5.2. ISR de EXTI2 (PC2 - Fotocompuerta 2): Decrementa la variable contador en -1 */
void EXTI2_IRQHandler(void) {
    if (EXTI->PR & EXTI_PR_PR2) {
        EXTI->PR = EXTI_PR_PR2;      /* Limpieza mediante escritura directa de '1' (W1TC) */
        (void)EXTI->PR;              /* Vaciado de pipeline de bus */

        contador = (contador == 0) ? 9999 : contador - 1;
        actualizar_digitos(contador);
    }
}

/* 5.3. ISR de TIM2: Gobernador del Refresco del Display (Multiplexado cada 3 ms) */
void TIM2_IRQHandler(void) {
    if (TIM2->SR & TIM_SR_UIF) {
        TIM2->SR = ~TIM_SR_UIF;      /* Limpieza del flag de interrupción (rc_w0) */
        FSM_Display();              /* Avanza un estado en la FSM del Display */
    }
}

/* 5.4. ISR de TIM11: Gobernador del LED de Estado PH1 (Blinky cada 500 ms) */
void TIM1_TRG_COM_TIM11_IRQHandler(void) {
    if (TIM11->SR & TIM_SR_UIF) {
        TIM11->SR = ~TIM_SR_UIF;    /* Limpieza del flag de interrupción (rc_w0) */
        GPIOH->ODR ^= (1U << 1);     /* Conmutación atómica del pin PH1 (Toggle) */
    }
}