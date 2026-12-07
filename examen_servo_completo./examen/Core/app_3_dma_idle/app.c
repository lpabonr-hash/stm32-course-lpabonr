/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/* reception by DMA, ended by the IDLE line */ // Archivo de aplicación de la Etapa 3 con recepción DMA y evento IDLE
#include <stdbool.h> // Incluye el tipo booleano bool, true y false
#include <stdio.h> // Incluye funciones estándar de formato como snprintf
#include <string.h> // Incluye funciones de cadenas como strlen
#include "stm32f4xx_hal.h" // Incluye los controladores HAL de STM32F4
#include "app.h" // Incluye la interfaz app_init() y app_loop()
#include "system.h" // Incluye Error_Handler() y utilidades del sistema

#define TX_TIMEOUT_MS 1000U // Tiempo máximo de espera en ms para transmisiones bloqueantes por UART
#define RX_DMA_SIZE 32U // Tamaño del búfer DMA; pequeño a propósito para forzar bloques en las pruebas

static UART_HandleTypeDef huart2; // Manejador de configuración y estado de USART2
static DMA_HandleTypeDef hdma_usart2_rx; // Manejador estático de DMA1 Stream 5; debe persistir toda la ejecución
static uint8_t rx_dma_buf[RX_DMA_SIZE]; // Búfer donde el DMA escribe los bytes recibidos por USART2_RX
static volatile bool rx_event_ready = false; // Indica a app_loop() que hay un bloque listo para leer
static volatile uint16_t rx_event_size = 0U; // Cantidad de bytes recibidos en el último evento DMA/IDLE
static volatile uint32_t rx_event_type = 0U; // Tipo de evento reportado por HAL_UARTEx_GetRxEventType()
static volatile uint32_t rx_error_count = 0U; // Contador de errores de recepción ocurridos en interrupción
static volatile uint32_t rx_last_error = 0U; // Código del último error de UART reportado por la HAL

static void uart2_init(void); // Declara la inicialización de la estructura y periférico USART2
static void uart2_start_rx(void); // Declara el arranque de recepción DMA hasta IDLE o llenado de búfer
static void uart2_send_text(const char *text); // Declara el envío de una cadena de texto por USART2
static void print_block(uint32_t event_type, uint16_t size); // Declara la impresión formateada de un bloque recibido
static void event_name(uint32_t event_type, char *name, size_t name_size); // Declara la conversión del tipo de evento a texto

/* Runs once at start-up, after the clock and the heartbeat.
   Configures USART2 and its DMA, prints the banner, starts the first reception. */ // Inicializa el periférico, muestra el mensaje inicial y arma el DMA
void app_init(void) // Función de arranque llamada una vez desde main()
{
    uart2_init(); // Configura USART2 y, vía HAL_UART_MspInit, relojes, pines, DMA y NVIC
    uart2_send_text("\r\nStage 3: DMA reception, ended by IDLE.\r\n"); // Envía el banner de inicio de la Etapa 3
    uart2_start_rx(); // Inicia la primera recepción DMA por evento IDLE o TC
}

/* Runs forever, called from main(). When the callback announces a block,
   it claims the event and prints the block; then it reports any error. */ // Revisa eventos de recepción y errores en cada iteración del bucle principal
void app_loop(void) // Bucle principal continuo invocado desde while (1) en main()
{
    static uint32_t reported_errors = 0U; // Lleva la cuenta de cuántos errores ya se informaron por consola
    char msg[64]; // Búfer temporal para construir el mensaje de error UART

    if (rx_event_ready) { // Comprueba si el callback anunció un nuevo bloque recibido
        uint16_t size_aux; // Copia local del tamaño del bloque recibido
        uint32_t type_aux; // Copia local del tipo de evento que cerró el bloque

        __disable_irq(); // Deshabilita interrupciones brevemente para leer tamaño y tipo de forma consistente
        size_aux = rx_event_size; // Captura el número de bytes del evento actual
        type_aux = rx_event_type; // Captura el tipo de evento actual
        rx_event_ready = false; // Limpia la bandera indicando que el evento fue reclamado
        __enable_irq(); // Rehabilita las interrupciones tras reclamar el evento

        print_block(type_aux, size_aux); // Formatea y envía por UART el contenido del bloque recibido
    }

    if (rx_error_count != reported_errors) { // Verifica si ocurrió algún error nuevo desde el último reporte
        reported_errors = rx_error_count; // Sincroniza el contador de errores ya reportados
        (void)snprintf(msg, sizeof msg, // Formatea el mensaje con el código hexadecimal del error UART
                       "\r\n[uart error 0x%02lX, reception restarted]\r\n", // Plantilla del aviso de error y reinicio
                       (unsigned long)rx_last_error); // Inserta el código de error convertido a unsigned long
        uart2_send_text(msg); // Envía el aviso del error por el puerto serie
    }
}

/* Interrupt side */ // Rutinas de servicio de interrupción y callbacks de la HAL

/* Interrupt handler of USART2: the IDLE line and reception errors arrive here. */ // Atiende las interrupciones propias de USART2 (como IDLE y errores)
void USART2_IRQHandler(void) // Nombre exacto de la tabla de vectores para USART2
{
    HAL_UART_IRQHandler(&huart2); // Delega el procesamiento de la interrupción UART a la HAL
}

/* Interrupt handler of DMA1 stream 5: "buffer full" (TC) and DMA errors arrive here.
   Without it, the HAL never learns that the DMA has finished. */ // Atiende las interrupciones de transferencia completa y errores del stream DMA RX
void DMA1_Stream5_IRQHandler(void) // Nombre exacto de la tabla de vectores para DMA1 Stream 5
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx); // Delega el procesamiento de la interrupción DMA a la HAL
}

/* Called by HAL_UART_Init() just before it writes the USART registers.
   We write our own version because the HAL defines this function as weak.
   It prepares everything around USART2: clocks, pins, DMA stream and NVIC. */ // Configura relojes, pines AF7, DMA1 Stream 5 Canal 4 y prioridades NVIC
void HAL_UART_MspInit(UART_HandleTypeDef *huart) // Hook llamado automáticamente por HAL_UART_Init()
{
    GPIO_InitTypeDef gpio = {0}; // Estructura de configuración GPIO inicializada a cero

    if (huart->Instance != USART2) { // Asegura que este MSP solo configure USART2
        return; // Sale si corresponde a otra instancia UART
    }

    /* 1. Clocks: USART2, its pins (GPIOA) and the DMA controller (DMA1) */ // Habilita los relojes antes de tocar registros
    __HAL_RCC_USART2_CLK_ENABLE(); // Enciende el reloj de USART2 en APB1
    __HAL_RCC_GPIOA_CLK_ENABLE(); // Enciende el reloj del puerto GPIOA
    __HAL_RCC_DMA1_CLK_ENABLE(); // Enciende el reloj del controlador DMA1 antes de inicializar el stream

    /* 2. Pins: PA2=TX, PA3=RX, both handed to USART2 through AF7 */ // Configura PA2 y PA3 en función alternativa AF7
    gpio.Pin = GPIO_PIN_2 | GPIO_PIN_3; // Selecciona los pines PA2 (TX) y PA3 (RX)
    gpio.Mode = GPIO_MODE_AF_PP; // Modo función alternativa push-pull
    gpio.Pull = GPIO_PULLUP; // Mantiene pull-up ya que una línea UART en reposo está en alto
    gpio.Speed = GPIO_SPEED_FREQ_HIGH; // Alta velocidad para los pines de comunicación serie
    gpio.Alternate = GPIO_AF7_USART2; // Asigna la función alternativa 7 (USART2)
    HAL_GPIO_Init(GPIOA, &gpio); // Aplica la configuración a los pines en GPIOA

    /* 3. DMA: stream 5, channel 4 is the request line of USART2_RX */ // Configura DMA1 Stream 5 Canal 4 para recibir desde USART2
    hdma_usart2_rx.Instance = DMA1_Stream5; // Selecciona el Stream 5 de DMA1
    hdma_usart2_rx.Init.Channel = DMA_CHANNEL_4; // Selecciona el Canal 4 (correspondiente a USART2_RX)
    hdma_usart2_rx.Init.Direction = DMA_PERIPH_TO_MEMORY; // Copia datos desde el periférico (USART2->DR) hacia memoria
    hdma_usart2_rx.Init.PeriphInc = DMA_PINC_DISABLE; // Mantiene fija la dirección del registro de datos del periférico
    hdma_usart2_rx.Init.MemInc = DMA_MINC_ENABLE; // Avanza automáticamente la dirección en el búfer de memoria
    hdma_usart2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE; // Lee datos de 1 byte desde el periférico
    hdma_usart2_rx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE; // Escribe datos de 1 byte en memoria
    hdma_usart2_rx.Init.Mode = DMA_NORMAL; // Modo normal: se detiene al completar la transferencia y se rearmará
    hdma_usart2_rx.Init.Priority = DMA_PRIORITY_HIGH; // Prioridad alta para el flujo de recepción DMA
    hdma_usart2_rx.Init.FIFOMode = DMA_FIFOMODE_DISABLE; // Modo directo sin FIFO habilitado
    if (HAL_DMA_Init(&hdma_usart2_rx) != HAL_OK) { // Inicializa el stream DMA y verifica que no haya fallo
        Error_Handler(); // Detiene el sistema en Error_Handler() si falla la inicialización DMA
    }
    __HAL_LINKDMA(huart, hdmarx, hdma_usart2_rx); // Vincula el manejador DMA RX al manejador UART

    /* 4. NVIC: the DMA stream (TC) and USART2 (IDLE, errors) */ // Configura y habilita las interrupciones en el NVIC
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 2, 0); // Asigna prioridad 2 (mayor urgencia que el heartbeat en 3)
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn); // Habilita en NVIC la interrupción de DMA1 Stream 5
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0); // Asigna prioridad 2 a la interrupción de USART2
    HAL_NVIC_EnableIRQ(USART2_IRQn); // Habilita en NVIC la interrupción de USART2
}

/* Called by the HAL, inside an interrupt, when a block has arrived (IDLE or TC).
   We write our own version because the HAL defines this function as __weak.
   Size = number of bytes in rx_dma_buf. It announces the block and restarts. */ // Registra el tamaño y tipo de evento y rearma la recepción DMA
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size) // Callback de la HAL al finalizar un bloque por IDLE o TC
{
    if (huart->Instance == USART2) { // Verifica que el evento provenga de USART2
        rx_event_size = Size; // Guarda cuántos bytes quedaron en rx_dma_buf
        rx_event_type = HAL_UARTEx_GetRxEventType(huart); // Guarda si fue IDLE, TC u otro evento
        rx_event_ready = true; // Marca que hay un bloque disponible para app_loop()
        uart2_start_rx(); // Rearma la recepción DMA desde el inicio del búfer
    }
}

/* Called by the HAL, inside an interrupt, when USART2 or its DMA reports an error.
   We write our own version because the HAL defines this function as __weak.
   In DMA mode every error stops the reception, so it records the error and restarts. */ // Guarda el código de error, incrementa el contador y rearma la recepción
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) // Callback de la HAL ante errores UART o DMA
{
    if (huart->Instance == USART2) { // Verifica que el error pertenezca a USART2
        rx_last_error = HAL_UART_GetError(huart); // Lee y guarda el código del error ocurrido
        rx_error_count++; // Incrementa el contador de errores para notificarlo en app_loop()
        uart2_start_rx(); // Rearma la recepción DMA tras detenerse por el error
    }
}

/* Private functions */ // Funciones auxiliares internas del módulo

/* Fills the USART2 handle and calls HAL_UART_Init(). Clocks, pins, DMA and NVIC
   are now set up by HAL_UART_MspInit(), which HAL_UART_Init() calls by itself. */ // Configura los parámetros de trama 115200 8N1 e inicializa USART2
static void uart2_init(void) // Inicializa la estructura huart2 y arranca el periférico vía HAL
{
    huart2.Instance = USART2; // Selecciona el periférico USART2
    huart2.Init.BaudRate = 115200U; // Configura la velocidad en 115200 baudios
    huart2.Init.WordLength = UART_WORDLENGTH_8B; // Trama de 8 bits de datos
    huart2.Init.StopBits = UART_STOPBITS_1; // 1 bit de parada (8N1)
    huart2.Init.Parity = UART_PARITY_NONE; // Sin bit de paridad (8N1)
    huart2.Init.Mode = UART_MODE_TX_RX; // Habilita transmisión y recepción
    huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE; // Sin control de flujo por hardware
    huart2.Init.OverSampling = UART_OVERSAMPLING_16; // Sobremuestreo estándar de 16 muestras por bit
    if (HAL_UART_Init(&huart2) != HAL_OK) { // Inicializa USART2 (y llama antes a HAL_UART_MspInit)
        Error_Handler(); // Detiene el sistema si HAL_UART_Init() devuelve error
    }
}

/* Starts a DMA reception into rx_dma_buf that ends at an IDLE line or when the
   buffer is full. The HAL also turns on the half-transfer event; we turn it off. */ // Inicia ReceiveToIdle_DMA y desactiva la interrupción de medio búfer (HT)
static void uart2_start_rx(void) // Arma una nueva transferencia DMA hasta IDLE o llenado completo
{
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart2, rx_dma_buf, RX_DMA_SIZE) == HAL_OK) { // Inicia recepción DMA con detección de IDLE
        __HAL_DMA_DISABLE_IT(&hdma_usart2_rx, DMA_IT_HT); // Desactiva HT para recibir solo bloques completos (IDLE o TC)
    }
}

/* Sends a C string and waits until it has left (blocking, as in Stage 1). */ // Envía una cadena terminada en '\0' de forma bloqueante
static void uart2_send_text(const char *text) // Transmite texto por USART2 con timeout
{
    (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text, // Envía el búfer de texto por sondeo/espera
                            (uint16_t)strlen(text), TX_TIMEOUT_MS); // Pasa la longitud en uint16_t y el timeout configurado
}

/* Prints one received block as [EVENT size bytes] 'text', reading rx_dma_buf
   directly. Bytes that cannot be shown, such as \r, appear as '.'. */ // Formatea los bytes imprimibles del bloque y muestra el evento y tamaño
static void print_block(uint32_t event_type, uint16_t size) // Construye y envía la línea descriptiva del bloque recibido
{
    char name[5]; // Almacena el nombre del evento (por ejemplo "IDLE" + '\0')
    char text[RX_DMA_SIZE + 1U]; // Almacena la versión imprimible del bloque más el terminador '\0'
    char msg[RX_DMA_SIZE + 32U]; // Almacena la línea final completa a transmitir por UART

    if (size > RX_DMA_SIZE) { // Limita size para no leer nunca fuera de rx_dma_buf
        size = RX_DMA_SIZE; // Ajusta size al máximo permitido por el búfer
    }

    for (uint16_t i = 0U; i < size; i++) { // Recorre cada byte recibido en el bloque
        uint8_t byte_aux = rx_dma_buf[i]; // Lee el byte i desde el búfer DMA
        text[i] = ((byte_aux >= 0x20U) && (byte_aux < 0x7FU)) ? (char)byte_aux : '.'; // Reemplaza caracteres no imprimibles por '.'
    }
    text[size] = '\0'; // Cierra la cadena text con carácter nulo

    event_name(event_type, name, sizeof name); // Obtiene el nombre legible del evento ("IDLE", "TC", etc.)
    (void)snprintf(msg, sizeof msg, "[%s %2u bytes] '%s'\r\n", // Formatea el evento, tamaño y texto recibido
                   name, (unsigned int)size, text); // Inserta el nombre del evento, el tamaño y la cadena
    uart2_send_text(msg); // Envía la línea formateada por el puerto serie
}

/* Writes the name of an event from HAL_UARTEx_GetRxEventType() into name[],
   an array that belongs to the caller (the same pattern as rx_ring_get()). */ // Traduce el código de evento HAL a su etiqueta de texto
static void event_name(uint32_t event_type, char *name, size_t name_size) // Escribe el nombre del evento en el búfer del llamador
{
    switch (event_type) { // Evalúa el código de evento recibido
    case HAL_UART_RXEVENT_IDLE: // Línea en reposo tras una ráfaga antes de llenar el búfer
        (void)snprintf(name, name_size, "IDLE"); // Escribe "IDLE" en name
        break; // Termina el caso IDLE
    case HAL_UART_RXEVENT_TC: // Transferencia completa: el búfer alcanzó RX_DMA_SIZE bytes
        (void)snprintf(name, name_size, "TC"); // Escribe "TC" en name
        break; // Termina el caso TC
    case HAL_UART_RXEVENT_HT: // Medio búfer completado (desactivado en uart2_start_rx)
        (void)snprintf(name, name_size, "HT"); // Escribe "HT" en name
        break; // Termina el caso HT
    default: // Cualquier otro código de evento no previsto
        (void)snprintf(name, name_size, "?"); // Escribe "?" si el evento no coincide con los anteriores
        break; // Termina el caso por defecto
    }
}