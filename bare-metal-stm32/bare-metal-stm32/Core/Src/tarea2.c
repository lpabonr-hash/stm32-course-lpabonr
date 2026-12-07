/*
 * ============================================================================
 *  Tarea #2 - Timers: simple, captura, PWM, encoder
 *  Taller V (2.0) - 2do Semestre 2026
 *  MCU: STM32F411RE (tarjeta Nucleo-F411RE) - bare-metal con CMSIS
 * ============================================================================
 *
 *  DESCRIPCION DEL HARDWARE
 *  ------------------------
 *  - Boton de reset: el boton negro RESET de la Nucleo, se puede presionar en cualquier momento.
 *  - LED de estado (blinky): un LED externo en PH1 con su resistencia, activo en alto.
 *  - LED RGB (catodo comun): cada color sale de un canal PWM y tiene su propia resistencia
 *    para limitar la corriente. Rojo = PB1, Verde = PB5, Azul = PC6.
 *  - DAC simple: el 4to canal PWM (PB0) pasa por un filtro pasa-bajos RC y por un buffer
 *    de voltaje (seguidor con el amplificador MCP6004). El voltaje de salida es
 *    V = 3.3 V * duty, o sea que varia de 0 V a 3.3 V.
 *  - Encoder rotativo (modulo de 5 pines): CLK = PA0, DT = PA1 y SW1 (el boton) = PA4.
 *  - Canal de captura: PB10 (entrada). Mide la frecuencia de la senal que le lleguen
 *    (maximo 3.3 V). Para probarlo se puede unir PB0 con PB10: el PWM sale a 30 kHz.
 *
 *  TABLA DE PINES
 *  --------------
 *    PH1   Salida GPIO       LED de estado (blinky)
 *    PA4   Entrada GPIO      SW1 del encoder (EXTI4, flanco de bajada, pull-up)
 *    PA0   TIM5_CH1 (AF2)    Encoder CLK
 *    PA1   TIM5_CH2 (AF2)    Encoder DT
 *    PC6   TIM3_CH1 (AF2)    PWM azul
 *    PB5   TIM3_CH2 (AF2)    PWM verde
 *    PB0   TIM3_CH3 (AF2)    PWM del DAC (filtro RC + buffer)
 *    PB1   TIM3_CH4 (AF2)    PWM rojo
 *    PB10  TIM2_CH3 (AF1)    Entrada de captura de frecuencia
 *
 *  TIMERS (todos con el reloj HSI de 16 MHz, sin PLL, preescaler de buses = 1)
 *  ----------------------------------------------------------------------------
 *    Timer_A  TIM11  Blinky de PH1. Interrupcion cada 500 ms (hace XOR del LED).
 *    Timer_B  TIM3   4 canales PWM a 30 kHz: CH1 = azul, CH2 = verde, CH3 = DAC, CH4 = rojo.
 *    Timer_C  TIM2   Captura de frecuencia en CH3 (PB10). Es de 32 bits, asi que mide
 *                    desde frecuencias muy bajas hasta decenas de kHz.
 *    Timer_D  TIM5   Encoder en modo hardware (TI1 y TI2). Cuenta 4 por cada "clic" del
 *                    encoder: positivo hacia CW y negativo hacia CCW.
 *    Timer_E  TIM4   Debounce del boton SW1 (50 ms), ver abajo.
 *
 *  COMO FUNCIONA EL SISTEMA
 *  ------------------------
 *  El programa es una maquina de estados (FSM). Las interrupciones son cortas, solo
 *  anotan lo que paso (banderas) y el while(1) del main hace el trabajo.
 *
 *  SW1 cambia entre 5 modos, en este orden:
 *    COLOR_ROJO  -> el encoder cambia solo el duty del rojo.
 *    COLOR_VERDE -> el encoder cambia solo el duty del verde.
 *    COLOR_AZUL  -> el encoder cambia solo el duty del azul.
 *    COLOR_ALL   -> el encoder cambia los tres colores a la vez.
 *    OTHERS      -> el encoder cambia el duty del 4to canal (DAC, 0 V a 3.3 V).
 *  Los demas duty permanecen sin cambio. Cada "clic" del encoder mueve el duty en 8 de
 *  533 pasos (~1.5 %), CW sube y CCW baja, con limite en 0 % y 100 %.
 *
 *  Debounce de SW1: el flanco de bajada de PA4 genera una interrupcion EXTI4. Esa
 *  interrupcion solo enmascara la linea (asi no vuelve a saltar por los rebotes) y levanta
 *  una bandera. La maquina de estados arranca TIM4 (50 ms) y, cuando TIM4 avisa, mira el
 *  pin: si sigue en bajo es una pulsacion valida y cambia el modo. Despues TIM4 sigue
 *  avisando cada 50 ms hasta que el boton se suelte, y solo ahi se vuelve a habilitar
 *  EXTI4. Asi el rebote al SOLTAR tampoco cuenta como otra pulsacion. Las dos
 *  interrupciones (EXTI4 y TIM4) solo levantan banderas, toda la logica esta en la FSM.
 *
 *  Captura: en cada flanco de subida en PB10, TIM2 guarda el valor del contador. La
 *  interrupcion resta la marca anterior (resta sin signo) y avisa. En el main se calcula
 *  frecuencia_hz = 16 MHz / tics. Si en 500 ms no llega ningun flanco se pone en 0
 *  ("sin senal"). El resultado se puede ver en el depurador en la variable frecuencia_hz.
 *
 *  Interrupciones utilizadas: TIM11 (blinky), TIM4 (debounce), EXTI4 (boton) y TIM2
 *  (captura). El PWM y el encoder los resuelve el hardware de los timers sin interrupcion.
 * ============================================================================
 */

/* ============================================================================
 *  1. LIBRERIAS Y CONSTANTES
 * ==========================================================================*/

#include <stdint.h>                     // tipos de ancho fijo: uint8_t, uint32_t, int32_t...
#include "stm32f411xe.h"                // registros y macros del STM32F411 (CMSIS)
#include "stm32f4xx.h"                  // funciones del nucleo, como NVIC_EnableIRQ

#define PWM_ARR          532            // 16 MHz / (532 + 1) = 30 kHz
#define PWM_MAX          (PWM_ARR + 1)  // 533 = 100 % de duty (el CCR igual al periodo da siempre alto)
#define PASO_DUTY        8              // cuanto cambia el duty por cada clic del encoder
#define CUENTAS_POR_PASO 4              // el timer cuenta 4 por cada clic del encoder
#define F_TIMER          16000000UL     // reloj de los timers en Hz

/* ============================================================================
 *  2. TIPOS DE LA MAQUINA DE ESTADOS
 * ==========================================================================*/

// Modos que selecciona SW1 (que duty mueve el encoder)
typedef enum {
    COLOR_ROJO,                         // solo el rojo
    COLOR_VERDE,                        // solo el verde
    COLOR_AZUL,                         // solo el azul
    COLOR_ALL,                          // los tres colores a la vez
    OTHERS                              // el 4to canal (DAC)
} modo_t;

// Estados de la FSM: cada estado hace una sola tarea y regresa a ESPERA
typedef enum {
    ESPERA,                             // reposo: solo busca eventos
    INICIAR_DEBOUNCE,                   // arranca TIM4 cuando llega el primer flanco de SW1
    REVISAR_BOTON,                      // TIM4 aviso: confirma la pulsacion o espera que suelte
    CAMBIAR_MODO,                       // pasa al siguiente modo
    ACTUALIZAR_PWM,                     // aplica el giro del encoder al duty que toque
    ACTUALIZAR_CAPTURA,                 // calcula la frecuencia con la ultima captura
    REVISAR_SENAL                       // pone la frecuencia en 0 si dejaron de llegar flancos
} estado_t;

// Eventos que se detectan en leer_evento()
typedef enum {
    EV_NINGUNO,                         // no paso nada
    EV_EXTI,                            // primer flanco de bajada de SW1
    EV_DEBOUNCE,                        // TIM4 aviso que pasaron 50 ms
    EV_ENCODER,                         // el encoder avanzo o retrocedio un clic completo
    EV_CAPTURA,                         // llego una captura nueva
    EV_REVISAR                          // pasaron 500 ms (blinky)
} evento_t;

/* ============================================================================
 *  3. VARIABLES GLOBALES
 * ==========================================================================*/

estado_t estado = ESPERA;               // estado actual de la FSM, arranca en reposo
modo_t modo = COLOR_ROJO;               // modo actual, arranca en rojo

// Banderas y datos que escriben las interrupciones (volatile: cambian fuera del flujo del main)
volatile uint8_t exti_flag = 0;         // EXTI4: primer flanco de bajada de SW1
volatile uint8_t debounce_flag = 0;     // TIM4: pasaron 50 ms
volatile uint8_t revisar_flag = 0;      // TIM11: pasaron 500 ms
volatile uint8_t captura_flag = 0;      // TIM2: llego una captura nueva
volatile uint32_t captura_prev = 0;     // ultima marca del contador de TIM2
volatile uint32_t captura_ticks = 0;    // tics entre las dos ultimas marcas

// Variables que solo usa el main
int32_t cuentas_pendientes = 0;         // cuentas del encoder que faltan por convertir en clics
uint32_t cuenta_anterior = 0;           // ultimo valor leido de TIM5->CNT
uint8_t captura_valida = 0;             // 0: la proxima marca solo se guarda, no se usa
uint8_t senal_vista = 0;                // 1: llegaron flancos en los ultimos 500 ms
uint8_t fase_boton = 0;                 // 0: esperando confirmar la pulsacion, 1: esperando que suelte

uint32_t duty_rojo = 0;                 // duty del rojo, de 0 a PWM_MAX
uint32_t duty_verde = 0;                // duty del verde
uint32_t duty_azul = 0;                 // duty del azul
uint32_t duty_dac = 0;                  // duty del 4to canal (DAC)
uint32_t frecuencia_hz = 0;             // resultado de la captura (mirar en el depurador)

/* ============================================================================
 *  4. PROTOTIPOS
 * ==========================================================================*/

// Inicializacion del hardware
void init_gpio (void);                  // todos los pines
void init_exti (void);                  // interrupcion externa de SW1
void init_TIM11 (void);                 // Timer_A: blinky
void init_TIM3 (void);                  // Timer_B: PWM
void init_TIM2 (void);                  // Timer_C: captura
void init_TIM5 (void);                  // Timer_D: encoder
void init_TIM4 (void);                  // Timer_E: debounce

// Funciones que usa la maquina de estados
evento_t leer_evento (void);            // convierte banderas y encoder en un evento
int32_t tomar_pasos (void);             // clics completos del encoder
uint32_t limitar_duty (int32_t valor);  // mantiene el duty entre 0 y PWM_MAX
void cambiar_duty (int32_t pasos);      // aplica los clics al duty segun el modo
void actualizar_pwm (void);             // escribe los duty en los registros CCR de TIM3
void actualizar_captura (void);         // de tics a frecuencia
void rearmar_boton (void);              // deja SW1 listo para la siguiente pulsacion

/* ============================================================================
 *  5. PROGRAMA PRINCIPAL (MAQUINA DE ESTADOS)
 * ==========================================================================*/

int main(void){
    evento_t evento;                    // evento que se evalua en cada vuelta

    init_gpio();                        // primero los pines (reloj de los puertos y funciones)
    init_exti();                        // interrupcion de SW1
    init_TIM3();                        // PWM
    init_TIM5();                        // encoder
    init_TIM2();                        // captura
    init_TIM4();                        // debounce (queda detenido hasta que se presione SW1)
    init_TIM11();                       // blinky (arranca de ultimo)

    actualizar_pwm();                   // carga los duty iniciales (todo apagado)

    while (1) {                         // ciclo infinito: nunca se bloquea, no hay delays
        switch (estado) {               // segun el estado actual

        case ESPERA:                    // reposo: es el unico estado que lee eventos
            evento = leer_evento();
            if (evento == EV_EXTI) {            // llego el primer flanco de SW1
                estado = INICIAR_DEBOUNCE;
            }
            else if (evento == EV_DEBOUNCE) {   // TIM4 aviso (pasaron 50 ms)
                estado = REVISAR_BOTON;
            }
            else if (evento == EV_ENCODER) {    // el encoder giro un clic o mas
                estado = ACTUALIZAR_PWM;
            }
            else if (evento == EV_CAPTURA) {    // llego una captura
                estado = ACTUALIZAR_CAPTURA;
            }
            else if (evento == EV_REVISAR) {    // pasaron 500 ms
                estado = REVISAR_SENAL;
            }
            break;

        case INICIAR_DEBOUNCE:          // llego el primer flanco de SW1: arranca el timer de 50 ms
            fase_boton = 0;             // primero hay que confirmar la pulsacion
            debounce_flag = 0;          // borra cualquier aviso viejo de TIM4
            TIM4->CNT = 0;              // el conteo de los 50 ms empieza desde cero
            TIM4->SR &= ~(TIM_SR_UIF);  // Clear update interrupt flag
            TIM4->CR1 |= TIM_CR1_CEN;   // Enable TIM4
            estado = ESPERA;
            break;

        case REVISAR_BOTON:             // TIM4 aviso que pasaron 50 ms
            if (fase_boton == 0) {                      // fase 1: confirmar la pulsacion
                if (!(GPIOA->IDR & GPIO_IDR_ID4)) {     // PA4 sigue en bajo: pulsacion valida
                    fase_boton = 1;                     // ahora esperamos a que suelte
                    estado = CAMBIAR_MODO;
                }
                else {                                  // PA4 ya estaba en alto: era ruido
                    rearmar_boton();
                    estado = ESPERA;
                }
            }
            else {                                      // fase 2: esperar que suelten el boton
                if (GPIOA->IDR & GPIO_IDR_ID4) {        // PA4 en alto: ya soltaron
                    rearmar_boton();
                }
                estado = ESPERA;                        // si no han soltado, TIM4 avisa en otros 50 ms
            }
            break;

        case CAMBIAR_MODO:              // SW1 valido: pasa al siguiente modo
            modo = (modo_t)((modo + 1) % 5);    // ROJO -> VERDE -> AZUL -> ALL -> OTHERS -> ROJO
            estado = ESPERA;
            break;

        case ACTUALIZAR_PWM:            // el encoder giro: cambia el duty y lo aplica
            cambiar_duty(tomar_pasos());        // clics del encoder -> duty segun el modo
            actualizar_pwm();                   // escribe los CCR
            estado = ESPERA;
            break;

        case ACTUALIZAR_CAPTURA:        // llego una captura: calcula la frecuencia
            actualizar_captura();
            estado = ESPERA;
            break;

        case REVISAR_SENAL:             // cada 500 ms: revisa si siguen llegando flancos
            if (senal_vista == 0) {     // en 500 ms no llego ningun flanco
                frecuencia_hz = 0;      // "sin senal"
                captura_valida = 0;     // la primera marca cuando vuelva solo se guarda
            }
            senal_vista = 0;            // empieza a contar otros 500 ms
            estado = ESPERA;
            break;

        default:                        // estado desconocido: se recupera hacia el reposo
            estado = ESPERA;
            break;
        }
    }
    return 0;
}

/* ============================================================================
 *  6. FUNCIONES DE LA MAQUINA DE ESTADOS
 * ==========================================================================*/

// Convierte lo que dejaron las interrupciones y el encoder en un evento.
// Prioridad: SW1 > debounce > encoder > captura > revisar senal
evento_t leer_evento(void){
    uint32_t cuenta;                    // valor actual del contador del encoder

    if (exti_flag) {                    // la ISR de EXTI4 dejo la bandera
        exti_flag = 0;                  // se baja para atenderla una sola vez
        return EV_EXTI;
    }

    if (debounce_flag) {                // la ISR de TIM4 dejo la bandera
        debounce_flag = 0;
        return EV_DEBOUNCE;
    }

    cuenta = TIM5->CNT;                 // lee el contador del encoder (lo mueve el hardware)
    cuentas_pendientes += (int32_t)(cuenta - cuenta_anterior); // lo que se movio desde la ultima vez, con signo: sirve CW y CCW
    cuenta_anterior = cuenta;           // guarda la lectura para la proxima vez
    if ((cuentas_pendientes >= CUENTAS_POR_PASO) || (cuentas_pendientes <= -CUENTAS_POR_PASO)) { // hay al menos un clic completo
        return EV_ENCODER;
    }

    if (captura_flag) {                 // la ISR de TIM2 dejo una captura nueva
        captura_flag = 0;
        return EV_CAPTURA;
    }

    if (revisar_flag) {                 // la ISR de TIM11 dejo el aviso de 500 ms
        revisar_flag = 0;
        return EV_REVISAR;
    }

    return EV_NINGUNO;                  // no paso nada
}

// Clics completos del encoder (positivos CW, negativos CCW). Lo que sobra queda pendiente
int32_t tomar_pasos(void){
    int32_t pasos = cuentas_pendientes / CUENTAS_POR_PASO;  // cuentas -> clics (la division entera descarta lo que sobra)
    cuentas_pendientes -= pasos * CUENTAS_POR_PASO;         // se descuentan solo las cuentas ya usadas
    return pasos;
}

// Mantiene el duty entre 0 % y 100 %
uint32_t limitar_duty(int32_t valor){
    if (valor < 0) {                    // no puede bajar de 0 %
        return 0;
    }
    if (valor > PWM_MAX) {              // no puede pasar de 100 %
        return PWM_MAX;
    }
    return (uint32_t)valor;             // esta dentro del rango
}

// Segun el modo, cambia el duty de uno o de varios canales
void cambiar_duty(int32_t pasos){
    int32_t cambio = pasos * PASO_DUTY; // cuanto sube o baja el duty (negativo si gira CCW)

    switch (modo) {
    case COLOR_ROJO:                    // solo el rojo
        duty_rojo = limitar_duty((int32_t)duty_rojo + cambio);
        break;
    case COLOR_VERDE:                   // solo el verde
        duty_verde = limitar_duty((int32_t)duty_verde + cambio);
        break;
    case COLOR_AZUL:                    // solo el azul
        duty_azul = limitar_duty((int32_t)duty_azul + cambio);
        break;
    case COLOR_ALL:                     // los tres a la vez
        duty_rojo = limitar_duty((int32_t)duty_rojo + cambio);
        duty_verde = limitar_duty((int32_t)duty_verde + cambio);
        duty_azul = limitar_duty((int32_t)duty_azul + cambio);
        break;
    case OTHERS:                        // el 4to canal (DAC)
        duty_dac = limitar_duty((int32_t)duty_dac + cambio);
        break;
    default:
        break;
    }
}

// Escribe los duty en los registros de comparacion de TIM3
void actualizar_pwm(void){
    TIM3->CCR1 = duty_azul;             // PC6
    TIM3->CCR2 = duty_verde;            // PB5
    TIM3->CCR3 = duty_dac;              // PB0
    TIM3->CCR4 = duty_rojo;             // PB1
}

// La division se hace aqui en el main y no en la interrupcion
void actualizar_captura(void){
    uint32_t ticks = captura_ticks;     // copia de los tics entre las dos ultimas marcas

    senal_vista = 1;                    // llegaron flancos: hay senal

    if (captura_valida == 0) {          // la primera marca no tiene con que restarse
        captura_valida = 1;             // desde la siguiente ya sirve
        return;
    }
    if (ticks != 0) {                   // evita dividir por cero
        frecuencia_hz = F_TIMER / ticks;    // frecuencia = reloj / tics por periodo
    }
}

// Deja SW1 listo para la siguiente pulsacion: para TIM4 y vuelve a habilitar EXTI4
void rearmar_boton(void){
    TIM4->CR1 &= ~(TIM_CR1_CEN);        // Disable TIM4
    TIM4->SR &= ~(TIM_SR_UIF);          // Clear update interrupt flag
    debounce_flag = 0;                  // borra avisos viejos de TIM4
    EXTI->PR = EXTI_PR_PR4;             // Borramos el rebote anotado (se limpia escribiendo 1)
    exti_flag = 0;                      // borra avisos viejos de EXTI4
    EXTI->IMR |= EXTI_IMR_MR4;          // habilitamos EXTI4 de nuevo
}

/* ============================================================================
 *  7. INICIALIZACION DE GPIO (PINES)
 * ==========================================================================*/

void init_gpio(void){
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;    // Enable GPIOA clock
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;    // Enable GPIOB clock
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN;    // Enable GPIOC clock
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOHEN;    // Enable GPIOH clock

    // ---------- PH1: LED de estado (blinky), salida push-pull ----------
    GPIOH->MODER &= ~(GPIO_MODER_MODE1);                    // Limpiamos la posicion 1
    GPIOH->MODER |= (0b01 << GPIO_MODER_MODE1_Pos);         // 01 = PH1 como salida
    GPIOH->OTYPER &= ~(GPIO_OTYPER_OT1);                    // 0 = push-pull (empuja en ambos sentidos)
    GPIOH->OSPEEDR &= ~(GPIO_OSPEEDR_OSPEED1);              // Limpiamos la posicion 1
    GPIOH->OSPEEDR |= (0b01 << GPIO_OSPEEDR_OSPEED1_Pos);   // 01 = velocidad media
    GPIOH->PUPDR &= ~(GPIO_PUPDR_PUPD1);                    // 00 = sin pull-up ni pull-down
    GPIOH->ODR |= (GPIO_ODR_OD1);                           // Encendemos el LED

    // ---------- PA4: SW1 del encoder, entrada con pull-up ----------
    GPIOA->MODER &= ~(GPIO_MODER_MODE4);                    // 00 = entrada
    GPIOA->PUPDR &= ~(GPIO_PUPDR_PUPD4);                    // Limpiamos la posicion 4
    GPIOA->PUPDR |= (0b01 << GPIO_PUPDR_PUPD4_Pos);         // 01 = pull-up (el boton conecta a tierra)

    // ---------- PA0 y PA1: CLK y DT del encoder (TIM5_CH1 y TIM5_CH2, AF2) ----------
    GPIOA->MODER &= ~(GPIO_MODER_MODE0 | GPIO_MODER_MODE1); // Limpiamos las posiciones 0 y 1
    GPIOA->MODER |= (0b10 << GPIO_MODER_MODE0_Pos);         // 10 = PA0 funcion alterna
    GPIOA->MODER |= (0b10 << GPIO_MODER_MODE1_Pos);         // 10 = PA1 funcion alterna
    GPIOA->AFR[0] &= ~(GPIO_AFRL_AFSEL0 | GPIO_AFRL_AFSEL1);// Limpiamos las funciones alternas
    GPIOA->AFR[0] |= (0b0010 << GPIO_AFRL_AFSEL0_Pos);      // AF2 = TIM5_CH1
    GPIOA->AFR[0] |= (0b0010 << GPIO_AFRL_AFSEL1_Pos);      // AF2 = TIM5_CH2
    GPIOA->PUPDR &= ~(GPIO_PUPDR_PUPD0 | GPIO_PUPDR_PUPD1);// Limpiamos las posiciones 0 y 1
    GPIOA->PUPDR |= (0b01 << GPIO_PUPDR_PUPD0_Pos);         // pull-up: el encoder es de contactos
    GPIOA->PUPDR |= (0b01 << GPIO_PUPDR_PUPD1_Pos);         // pull-up

    // ---------- PC6: PWM azul (TIM3_CH1, AF2) ----------
    GPIOC->MODER &= ~(GPIO_MODER_MODE6);                    // Limpiamos la posicion 6
    GPIOC->MODER |= (0b10 << GPIO_MODER_MODE6_Pos);         // 10 = funcion alterna
    GPIOC->OTYPER &= ~(GPIO_OTYPER_OT6);                    // push-pull
    GPIOC->OSPEEDR |= (0b10 << GPIO_OSPEEDR_OSPEED6_Pos);   // 10 = velocidad alta (flancos limpios a 30 kHz)
    GPIOC->AFR[0] &= ~(GPIO_AFRL_AFSEL6);                   // Limpiamos la funcion alterna
    GPIOC->AFR[0] |= (0b0010 << GPIO_AFRL_AFSEL6_Pos);      // AF2 = TIM3_CH1

    // ---------- PB5 (verde, CH2), PB0 (DAC, CH3) y PB1 (rojo, CH4): TIM3, AF2 ----------
    GPIOB->MODER &= ~(GPIO_MODER_MODE0 | GPIO_MODER_MODE1 | GPIO_MODER_MODE5); // Limpiamos las posiciones 0, 1 y 5
    GPIOB->MODER |= (0b10 << GPIO_MODER_MODE0_Pos);         // 10 = PB0 funcion alterna
    GPIOB->MODER |= (0b10 << GPIO_MODER_MODE1_Pos);         // 10 = PB1 funcion alterna
    GPIOB->MODER |= (0b10 << GPIO_MODER_MODE5_Pos);         // 10 = PB5 funcion alterna
    GPIOB->OTYPER &= ~(GPIO_OTYPER_OT0 | GPIO_OTYPER_OT1 | GPIO_OTYPER_OT5); // push-pull
    GPIOB->OSPEEDR |= (0b10 << GPIO_OSPEEDR_OSPEED0_Pos);   // velocidad alta
    GPIOB->OSPEEDR |= (0b10 << GPIO_OSPEEDR_OSPEED1_Pos);   // velocidad alta
    GPIOB->OSPEEDR |= (0b10 << GPIO_OSPEEDR_OSPEED5_Pos);   // velocidad alta
    GPIOB->AFR[0] &= ~(GPIO_AFRL_AFSEL0 | GPIO_AFRL_AFSEL1 | GPIO_AFRL_AFSEL5); // Limpiamos las funciones alternas
    GPIOB->AFR[0] |= (0b0010 << GPIO_AFRL_AFSEL0_Pos);      // AF2 = TIM3_CH3
    GPIOB->AFR[0] |= (0b0010 << GPIO_AFRL_AFSEL1_Pos);      // AF2 = TIM3_CH4
    GPIOB->AFR[0] |= (0b0010 << GPIO_AFRL_AFSEL5_Pos);      // AF2 = TIM3_CH2

    // ---------- PB10: entrada de captura (TIM2_CH3, AF1) ----------
    GPIOB->MODER &= ~(GPIO_MODER_MODE10);                   // Limpiamos la posicion 10
    GPIOB->MODER |= (0b10 << GPIO_MODER_MODE10_Pos);        // 10 = funcion alterna
    GPIOB->PUPDR &= ~(GPIO_PUPDR_PUPD10);                   // Limpiamos la posicion 10
    GPIOB->PUPDR |= (0b10 << GPIO_PUPDR_PUPD10_Pos);        // 10 = pull-down: si nadie la maneja, no queda flotando
    GPIOB->AFR[1] &= ~(GPIO_AFRH_AFSEL10);                  // Limpiamos la funcion alterna (pines 8 a 15 estan en AFR[1])
    GPIOB->AFR[1] |= (0b0001 << GPIO_AFRH_AFSEL10_Pos);     // AF1 = TIM2_CH3
}

/* ============================================================================
 *  8. INICIALIZACION DE EXTI (INTERRUPCION EXTERNA DE SW1)
 * ==========================================================================*/

void init_exti(void){
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;       // Enable SYSCFG clock (ahi vive el multiplexor de EXTI)
    SYSCFG->EXTICR[1] &= ~(SYSCFG_EXTICR2_EXTI4);   // EXTI4 conectada al puerto A (0b0000 = PA4)
    EXTI->RTSR &= ~(EXTI_RTSR_TR4);             // sin disparo por flanco de subida
    EXTI->FTSR |= EXTI_FTSR_TR4;                // disparo por flanco de bajada (cuando se presiona el boton)
    EXTI->PR = EXTI_PR_PR4;                     // Borramos cualquier flanco anotado (se limpia escribiendo 1)
    EXTI->IMR |= EXTI_IMR_MR4;                  // Desenmascaramos la linea 4 (permite la interrupcion)
    NVIC_EnableIRQ(EXTI4_IRQn);                 // Enable EXTI4 interrupt in NVIC (el segundo interruptor)
}

/* ============================================================================
 *  9. INICIALIZACION DE TIMERS
 * ==========================================================================*/

// ---------- Timer_A: TIM11, blinky cada 500 ms ----------
void init_TIM11(void){
    RCC->APB2ENR |= RCC_APB2ENR_TIM11EN;        // Enable TIM11 clock
    TIM11->PSC = 1600 - 1;                      // 16 MHz / 1600 = 10 kHz (1 tic = 0.1 ms)
    TIM11->ARR = 5000 - 1;                      // 5000 tics = 500 ms
    TIM11->DIER |= TIM_DIER_UIE;                // Enable update interrupt (primer interruptor)
    TIM11->CR1 |= TIM_CR1_ARPE;                 // Enable auto-reload preload
    TIM11->SR &= ~(TIM_SR_UIF);                 // Clear update interrupt flag
    NVIC_EnableIRQ(TIM1_TRG_COM_TIM11_IRQn);    // Enable TIM11 interrupt in NVIC (segundo interruptor)
    TIM11->CR1 |= TIM_CR1_CEN;                  // Enable TIM11 (siempre de ultimo)
}

// ---------- Timer_B: TIM3, 4 canales PWM a 30 kHz ----------
void init_TIM3(void){
    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;         // Enable TIM3 clock
    TIM3->PSC = 0;                              // sin division: el timer cuenta a 16 MHz
    TIM3->ARR = PWM_ARR;                        // 533 tics por periodo -> 30 kHz
    TIM3->CCR1 = 0;                             // todos los canales arrancan apagados
    TIM3->CCR2 = 0;
    TIM3->CCR3 = 0;
    TIM3->CCR4 = 0;
    TIM3->CCMR1 &= ~(TIM_CCMR1_OC1M | TIM_CCMR1_OC2M);      // Clear output compare mode (canales 1 y 2)
    TIM3->CCMR1 |= (0b110 << TIM_CCMR1_OC1M_Pos);           // 110 = PWM modo 1 en el canal 1 (alto mientras CNT < CCR)
    TIM3->CCMR1 |= (0b110 << TIM_CCMR1_OC2M_Pos);           // PWM modo 1 en el canal 2
    TIM3->CCMR1 |= TIM_CCMR1_OC1PE;             // Enable preload canal 1 (el CCR nuevo entra al final del periodo)
    TIM3->CCMR1 |= TIM_CCMR1_OC2PE;             // Enable preload canal 2
    TIM3->CCMR2 &= ~(TIM_CCMR2_OC3M | TIM_CCMR2_OC4M);      // Clear output compare mode (canales 3 y 4)
    TIM3->CCMR2 |= (0b110 << TIM_CCMR2_OC3M_Pos);           // PWM modo 1 en el canal 3
    TIM3->CCMR2 |= (0b110 << TIM_CCMR2_OC4M_Pos);           // PWM modo 1 en el canal 4
    TIM3->CCMR2 |= TIM_CCMR2_OC3PE;             // Enable preload canal 3
    TIM3->CCMR2 |= TIM_CCMR2_OC4PE;             // Enable preload canal 4
    TIM3->CCER |= (TIM_CCER_CC1E | TIM_CCER_CC2E | TIM_CCER_CC3E | TIM_CCER_CC4E);  // Enable output: conecta los 4 canales a sus pines
    TIM3->CR1 |= TIM_CR1_ARPE;                  // Enable auto-reload preload
    TIM3->EGR |= TIM_EGR_UG;                    // Generate an update event to load the values
    TIM3->CR1 |= TIM_CR1_CEN;                   // Enable TIM3
}

// ---------- Timer_C: TIM2 (32 bits), captura de frecuencia en CH3 (PB10) ----------
void init_TIM2(void){
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;         // Enable TIM2 clock
    TIM2->PSC = 0;                              // 16 MHz: 1 tic = 62.5 ns
    TIM2->ARR = 0xFFFFFFFF;                     // contador libre, todo el rango de 32 bits (da la vuelta cada ~268 s)
    TIM2->CCMR2 &= ~(TIM_CCMR2_CC3S | TIM_CCMR2_IC3PSC | TIM_CCMR2_IC3F);   // Limpiamos: modo, divisor y filtro del canal 3
    TIM2->CCMR2 |= (0b01 << TIM_CCMR2_CC3S_Pos);            // 01 = CH3 es entrada (TI3)
    TIM2->CCMR2 |= (0b0011 << TIM_CCMR2_IC3F_Pos);          // filtro de ruido: acepta el flanco si se mantiene unas muestras
    TIM2->CCER &= ~(TIM_CCER_CC3P | TIM_CCER_CC3NP);        // 00 = captura en flanco de subida
    TIM2->CCER |= TIM_CCER_CC3E;                // Enable captura en el canal 3
    TIM2->EGR |= TIM_EGR_UG;                    // Generate an update event
    TIM2->SR = 0;                               // Clear flags (captura ocurrida y captura perdida)
    TIM2->DIER |= TIM_DIER_CC3IE;               // Enable capture interrupt (primer interruptor)
    NVIC_EnableIRQ(TIM2_IRQn);                  // Enable TIM2 interrupt in NVIC (segundo interruptor)
    TIM2->CR1 |= TIM_CR1_CEN;                   // Enable TIM2
}

// ---------- Timer_D: TIM5 (32 bits), encoder en modo hardware ----------
void init_TIM5(void){
    RCC->APB1ENR |= RCC_APB1ENR_TIM5EN;         // Enable TIM5 clock
    TIM5->PSC = 0;                              // sin division
    TIM5->ARR = 0xFFFFFFFF;                     // contador libre de 32 bits
    TIM5->CR1 &= ~(TIM_CR1_CKD);                // Limpiamos el divisor del reloj del filtro
    TIM5->CR1 |= (0b10 << TIM_CR1_CKD_Pos);     // 10 = el reloj del filtro es el del timer dividido por 4
    TIM5->CCMR1 &= ~(TIM_CCMR1_CC1S | TIM_CCMR1_CC2S);     // Limpiamos el modo de los canales 1 y 2
    TIM5->CCMR1 |= (0b01 << TIM_CCMR1_CC1S_Pos);            // 01 = CH1 es entrada (TI1, el CLK)
    TIM5->CCMR1 |= (0b01 << TIM_CCMR1_CC2S_Pos);            // 01 = CH2 es entrada (TI2, el DT)
    TIM5->CCMR1 &= ~(TIM_CCMR1_IC1F | TIM_CCMR1_IC2F);      // Limpiamos los filtros
    TIM5->CCMR1 |= (0b1111 << TIM_CCMR1_IC1F_Pos);          // filtro maximo contra rebotes en CLK
    TIM5->CCMR1 |= (0b1111 << TIM_CCMR1_IC2F_Pos);          // filtro maximo contra rebotes en DT
    TIM5->CCER &= ~(TIM_CCER_CC1P | TIM_CCER_CC2P);         // flancos sin invertir
    TIM5->CCER |= (TIM_CCER_CC1E | TIM_CCER_CC2E);          // Enable los dos canales
    TIM5->SMCR &= ~(TIM_SMCR_SMS);              // Limpiamos el modo del esclavo
    TIM5->SMCR |= (0b011 << TIM_SMCR_SMS_Pos);  // 011 = modo encoder 3: cuenta con los flancos de TI1 y TI2
    TIM5->CNT = 0;                              // el conteo empieza en cero
    TIM5->CR1 |= TIM_CR1_CEN;                   // Enable TIM5
}

// ---------- Timer_E: TIM4, debounce de SW1 (50 ms). Solo arranca cuando se presiona el boton ----------
void init_TIM4(void){
    RCC->APB1ENR |= RCC_APB1ENR_TIM4EN;         // Enable TIM4 clock
    TIM4->PSC = 1600 - 1;                       // 16 MHz / 1600 = 10 kHz (1 tic = 0.1 ms)
    TIM4->ARR = 500 - 1;                        // 500 tics = 50 ms
    TIM4->CR1 |= TIM_CR1_ARPE;                  // Enable auto-reload preload
    TIM4->EGR |= TIM_EGR_UG;                    // Generate an update event to load the values
    TIM4->SR &= ~(TIM_SR_UIF);                  // Clear update interrupt flag (el UG de arriba la levanto)
    TIM4->DIER |= TIM_DIER_UIE;                 // Enable update interrupt (primer interruptor)
    NVIC_EnableIRQ(TIM4_IRQn);                  // Enable TIM4 interrupt in NVIC (segundo interruptor)
                                                // OJO: no se habilita CEN aqui, la FSM lo arranca
}

/* ============================================================================
 *  10. INTERRUPCIONES (CALLBACKS) - todas cortas, solo levantan banderas
 * ==========================================================================*/

// SW1 (PA4): primer flanco de bajada. Solo enmascara la linea y avisa
void EXTI4_IRQHandler(void){
    if (EXTI->PR & EXTI_PR_PR4) {               // Check if the pending flag is set
        EXTI->PR = EXTI_PR_PR4;                 // Clear pending flag (se limpia escribiendo 1)
        EXTI->IMR &= ~(EXTI_IMR_MR4);           // Enmascaramos EXTI4: los rebotes ya no interrumpen
        exti_flag = 1;                          // la FSM arranca el debounce
    }
}

// Debounce: TIM4 solo avisa que pasaron 50 ms
void TIM4_IRQHandler(void){
    if (TIM4->SR & TIM_SR_UIF) {                // Check if update interrupt flag is set
        TIM4->SR &= ~TIM_SR_UIF;                // Clear update interrupt flag
        debounce_flag = 1;                      // la FSM revisa el boton
    }
}

// Captura: lee la marca, resta la anterior y avisa. Leer CCR3 borra la bandera
void TIM2_IRQHandler(void){
    uint32_t ahora = TIM2->CCR3;                // valor del contador en el flanco (leerlo reconoce el evento)
    captura_ticks = ahora - captura_prev;       // resta sin signo, sirve aunque el contador de la vuelta
    captura_prev = ahora;                       // esta marca es la anterior de la proxima
    captura_flag = 1;                           // la FSM calcula la frecuencia
}

// Blinky: XOR del LED y aviso para revisar la senal de captura
void TIM1_TRG_COM_TIM11_IRQHandler(void){
    if (TIM11->SR & TIM_SR_UIF) {               // Check if update interrupt flag is set
        TIM11->SR &= ~TIM_SR_UIF;               // Clear update interrupt flag
        GPIOH->ODR ^= GPIO_ODR_OD1;             // Toggle the state of the LED on PH1
        revisar_flag = 1;                       // la FSM revisa si sigue llegando senal
    }
}