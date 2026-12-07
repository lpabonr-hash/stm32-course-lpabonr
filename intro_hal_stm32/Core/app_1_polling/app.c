/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/*          app.c — Etapa 1: UART bloqueante (polling)          */

/*                Librerías necesarias                */
#include <stdio.h>                  // snprintf, para armar los mensajes
#include <string.h>                 // strlen, para medir el texto a enviar
#include "stm32f4xx_hal.h"          // HAL completa: GPIO, RCC, UART
#include "app.h"                    // prototipos de app_init() y app_loop()
#include "system.h"                 // para poder llamar a Error_Handler()

/*                    Constantes                    */
#define TX_TIMEOUT_MS   100U        // tiempo máximo que aceptamos esperar al transmitir
#define RX_TIMEOUT_MS    10U        // cuánto espera app_loop() por un byte
#define TICK_PERIOD_MS 1000U        // una línea "tick" por segundo

/*                Variables privadas                */
static UART_HandleTypeDef huart2;   // handle del USART2; static = solo este archivo lo usa

/*              Prototipos privados              */
static void uart2_init(void);                       // configura pines y USART2
static void uart2_send_text(const char *text);      // envía un texto terminado en '\0'

/*              Inicialización de la app              */
void app_init(void)                 // main.c la llama una vez, con el reloj y el heartbeat ya corriendo
{
    uart2_init();                                                   // levanta el USART2
    uart2_send_text("\r\nStage 1: polling. Type something.\r\n");   // banner de bienvenida
}

/*                  Bucle de la app                  */
void app_loop(void)                 // main.c la llama una y otra vez desde el while (1)
{
    static uint32_t last_tick_ms = 0U;      // instante del último tick; static = conserva el valor entre llamadas
    static uint32_t tick_count = 0U;        // cuántos ticks van
    uint8_t byte_aux;                       // el byte recibido (1 byte, igual que lo que lee la UART)
    char msg[40];                           // buffer para armar los mensajes

    /*                 1. Un tick por segundo                 */
    if ((HAL_GetTick() - last_tick_ms) >= TICK_PERIOD_MS) {     // ¿pasó un segundo desde el último tick?
        last_tick_ms = HAL_GetTick();                           // anota el instante actual
        tick_count++;                                           // un tick más
        (void)snprintf(msg, sizeof msg, "tick %lu at %lu ms\r\n",   // arma el texto sin pasarse del tamaño de msg
                       (unsigned long)tick_count, (unsigned long)last_tick_ms);     // contador e instante, como unsigned long para %lu
        uart2_send_text(msg);                                   // lo envía por la UART
    }

    /*            2. Esperar un byte y describirlo            */
    // la CPU queda bloqueada dentro de HAL_UART_Receive hasta RX_TIMEOUT_MS
    if (HAL_UART_Receive(&huart2, &byte_aux, 1U, RX_TIMEOUT_MS) == HAL_OK) {    // ¿llegó un byte a tiempo?
        char shown = ((byte_aux >= 0x20U) && (byte_aux < 0x7FU)) ? (char)byte_aux : '.';    // si es imprimible lo muestra; si no, un punto
        (void)snprintf(msg, sizeof msg, "rx: '%c' 0x%02X\r\n", shown, byte_aux);    // carácter y valor en hexadecimal
        uart2_send_text(msg);                                   // devuelve la descripción por la UART
    }
}

/*                 Configuración del USART2                 */
static void uart2_init(void)        // mismo orden que heartbeat_init(): relojes, pines, periférico
{
    GPIO_InitTypeDef gpio = {0};            // configuración de pines, en cero

    /*                1. Relojes                */
    __HAL_RCC_USART2_CLK_ENABLE();          // reloj del USART2 (está en APB1)
    __HAL_RCC_GPIOA_CLK_ENABLE();           // reloj del puerto A, donde están sus pines

    /*                2. Pines PA2 y PA3                */
    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3;   // PA2 = TX, PA3 = RX, ambos entregados al USART2
    gpio.Mode      = GPIO_MODE_AF_PP;           // función alterna, push-pull
    gpio.Pull      = GPIO_PULLUP;               // pull-up: una línea UART en reposo está en alto
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;      // velocidad alta de flanco
    gpio.Alternate = GPIO_AF7_USART2;           // función alterna 7 = USART2
    HAL_GPIO_Init(GPIOA, &gpio);                // aplica la configuración al puerto A

    /*          3. Periférico: 115200 baudios, 8N1          */
    huart2.Instance          = USART2;                      // cuál periférico se configura
    huart2.Init.BaudRate     = 115200U;                     // velocidad: 115200 baudios
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;          // 8 bits de datos
    huart2.Init.StopBits     = UART_STOPBITS_1;             // 1 bit de parada
    huart2.Init.Parity       = UART_PARITY_NONE;            // sin paridad
    huart2.Init.Mode         = UART_MODE_TX_RX;             // transmite y recibe
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;         // sin control de flujo
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;        // sobremuestreo x16
    if (HAL_UART_Init(&huart2) != HAL_OK) {                 // aplica la configuración; si falla...
        Error_Handler();                                    // ...se detiene todo y el LED se congela
    }

    /*        4. NVIC: nada que hacer, el polling no usa interrupciones        */
}

/*                   Envío de texto                   */
// envía un texto y espera hasta que sale (bloqueante); si se pierde un mensaje no es grave, por eso se ignora el estado
static void uart2_send_text(const char *text)
{
    (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text,         // envía los bytes del texto
                            (uint16_t)strlen(text), TX_TIMEOUT_MS); // cantidad = largo del texto, con tiempo máximo
}

