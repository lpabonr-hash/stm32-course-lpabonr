/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/* recepción de datos por UART mediante interrupciones */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "system.h"
#include "commands.h"
#include "cmd_parser.h"

#define TX_TIMEOUT_MS  180U                         // Tiempo máximo de espera para completar una transmisión
#define RX_RING_SIZE  64U              // Tamaño del buffer circular; debe ser potencia de dos
#define LINE_MAX_LEN 63U                           

static char line[LINE_MAX_LEN + 1U];          // Buffer para almacenar la línea de texto recibida
static UART_HandleTypeDef huart2;                    // Estructura que contiene la configuración de USART2
static uint8_t rx_byte;                              // Variable donde HAL almacena el byte recibido
static uint8_t rx_ring[RX_RING_SIZE];                // Buffer circular utilizado para almacenar los bytes recibidos
static uint16_t line_len=0U;
static volatile uint16_t rx_head = 0U;               // Índice de escritura del buffer, actualizado por la interrupción
static volatile uint16_t rx_tail = 0U;               // Índice de lectura del buffer, actualizado por el programa principal
static volatile uint32_t rx_error_count = 0U;        // Contador de errores ocurridos durante la recepción
static volatile uint32_t rx_last_error = 0U;         // Código del último error detectado por USART2

static void uart2_init(void);                        // Configura USART2 y habilita su interrupción
static void uart2_start_rx(void);                    // Inicia la recepción de un byte mediante interrupción
static void line_execute(void);
static void uart2_send_text(const char *text);        // Transmite una cadena de caracteres por USART2
static void rx_ring_put(uint8_t byte_to_put);         // Almacena un byte recibido en el buffer circular
static void line_add_byte(uint8_t new_byte);
static bool rx_ring_get(uint8_t *byte_to_get);        // Extrae un byte del buffer circular
static bool line_too_long = false;


void app_init(void)                                         // Función de inicialización ejecutada una sola vez
{
    uart2_init();                                           // Configura el periférico USART2
    uart2_send_text("\r\nStage 2: interrupt reception.\r\n"); // Envía un mensaje de inicio al terminal
    uart2_start_rx();                                       // Habilita la recepción inicial de datos
}


void app_loop(void)                                        // Función ejecutada continuamente desde el programa principal
{
    static uint32_t reported_errors = 0U;                  // Guarda el número de errores que ya fueron reportados
    uint8_t byte_aux;                                      // Variable temporal para almacenar un byte extraído
    char msg[64];                                          // Buffer para construir mensajes de salida

    while (rx_ring_get(&byte_aux)) {                       // Procesa todos los bytes disponibles en el buffer
        
        line_add_byte(byte_aux);                             // Agrega el byte a la línea de texto en construcción
        
        char shown = (byte_aux >= 0x20U && (byte_aux <= 0x7FU)) ? (char)byte_aux : '.'; // Filtra caracteres imprimibles

        (void)snprintf(msg, sizeof msg, "rx: '%c' 0x%02X\r\n", shown, byte_aux); // Construye el mensaje con carácter y hexadecimal
        uart2_send_text(msg);                              // Envía el mensaje por UART
    }

    if (rx_error_count != reported_errors) {               // Comprueba si se han producido nuevos errores

        reported_errors = rx_error_count;                  // Actualiza el número de errores ya reportados

        (void)snprintf(msg, sizeof msg, "\r\nuart error 0x%02lX, reception restarted\r\n",
                       (unsigned long)rx_last_error);      // Construye el mensaje con el código del error

        uart2_send_text(msg);                              // Informa del error a través del terminal
    }
}


/* --------------------- Gestión de interrupciones --------------------- */

void USART2_IRQHandler(void)                              // Rutina de interrupción asociada a USART2
{
    HAL_UART_IRQHandler(&huart2);                         // Delega a HAL la gestión del evento de interrupción
}


void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)   // Callback ejecutado cuando se recibe un byte completo
{
    if (huart->Instance == USART2) {                      // Comprueba que el evento provenga de USART2

        rx_ring_put(rx_byte);                             // Almacena el byte recibido en el buffer circular
        uart2_start_rx();                                 // Solicita la recepción del siguiente byte
    }
}


void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)     // Callback ejecutado cuando ocurre un error en UART
{
    if (huart->Instance == USART2) {                      // Comprueba que el error corresponda a USART2

        rx_last_error = HAL_UART_GetError(huart);         // Obtiene el código del error detectado
        rx_error_count++;                                  // Incrementa el contador de errores
        uart2_start_rx();                                 // Reinicia la recepción para continuar comunicando
    }
}


/* --------------------- Funciones privadas --------------------- */
static void  line_add_byte(uint8_t new_byte)
{
    static uint8_t previous_byte = 0U;

    if (new_byte == '\n' && previous_byte == '\r') {      // Detecta el final de línea CRLF
        previous_byte = new_byte;                                   // Reinicia el byte previo
        return;
    }
    previous_byte = new_byte;                              // Actualiza el byte previo
    
    if((new_byte == '\r') || (new_byte == '\n')) {
        uart2_send_text("\r\n");                              // Envía un salto de línea al terminal
        line_execute();                                           // Procesa la línea completa recibida
        uart2_send_text(">");
    }
    else if (line_len < LINE_MAX_LEN) {                    // Verifica que la línea no exceda el tamaño máximo
        line[line_len] = (char)new_byte;                  // Agrega el nuevo byte a la línea y actualiza la longitud
        line_len++;
        (void)HAL_UART_Transmit(&huart2, &new_byte, 1U, TX_TIMEOUT_MS);
    }
    else {
        line_too_long = true;                               // Marca que la línea es demasiado larga
    }
}
static void line_execute(void) // Procesa la línea acumulada, ejecuta el comando y limpia el búfer
{
    cmd_t cmd; // Estructura donde cmd_parse() guardará el comando y sus argumentos
    char reply[96]; // Búfer temporal para la respuesta del comando

    if (line_too_long) { // Si la línea superó el máximo permitido antes de terminar
        uart2_send_text("error: line too long\r\n"); // Envía el mensaje de error por línea demasiado larga
    } else { // La línea cabe en el búfer
        line[line_len] = '\0'; // Añade el terminador nulo para tratar line como cadena de C
        if (cmd_parse(line, &cmd)) { // Divide la línea en palabras; devuelve false si estaba vacía
            commands_execute(&cmd, reply, sizeof reply); // Ejecuta el comando y escribe la respuesta en reply
            uart2_send_text(reply); // Envía la respuesta del comando por UART
            uart2_send_text("\r\n"); // Añade salto de línea al final de la respuesta
        }
    }

    line_len = 0U; // Reinicia la longitud de la línea para la siguiente entrada
    line_too_long = false; // Limpia el indicador de línea larga para la siguiente entrada
}
static void uart2_init(void)                              // Configura USART2 y su sistema de interrupciones
{
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);              // Establece la prioridad de la interrupción USART2
    HAL_NVIC_EnableIRQ(USART2_IRQn);                      // Habilita la interrupción USART2 en el NVIC
}


static void uart2_start_rx(void)                          // Solicita la recepción de un byte mediante interrupción
{
    (void)HAL_UART_Receive_IT(&huart2, &rx_byte, 1U);     // Inicia la recepción de un byte sin bloquear el programa
}


static void uart2_send_text(const char *text)              // Función encargada de transmitir una cadena de texto
{
    (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text,
                           (uint16_t)strlen(text), TX_TIMEOUT_MS); // Envía la cadena y espera hasta finalizar
}


static void rx_ring_put(uint8_t byte_to_put)               // Inserta un byte en el buffer circular
{
    uint16_t next = (uint16_t)((rx_head + 1U) & (RX_RING_SIZE - 1U)); // Calcula la siguiente posición de escritura

    if (next != rx_tail) {                                 // Verifica que el buffer no esté lleno

        rx_ring[rx_head] = byte_to_put;                    // Guarda el byte en la posición actual
        rx_head = next;                                     // Actualiza el índice de escritura
    }
}


static bool rx_ring_get(uint8_t *byte_to_get)               // Extrae un byte del buffer circular
{
    if (rx_tail == rx_head) {                              // Comprueba si el buffer está vacío
        return false;                                       // Retorna falso cuando no hay datos disponibles
    }

    *byte_to_get = rx_ring[rx_tail];                       // Copia el byte almacenado hacia la variable de salida
    rx_tail = (uint16_t)((rx_tail + 1U) & (RX_RING_SIZE - 1U)); // Avanza el índice de lectura dentro del buffer

    return true;                                           // Indica que se extrajo correctamente un byte
}