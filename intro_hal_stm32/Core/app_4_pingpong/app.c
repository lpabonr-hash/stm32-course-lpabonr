/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/*  ping-pong reception, DMA transmission, commands */ // Archivo principal de la aplicación ping-pong con TX DMA, comandos y PWM inicializado
#include <stdbool.h> // Incluye el tipo booleano bool, true y false
#include <stdio.h> // Incluye funciones estándar de formato como snprintf
#include <string.h> // Incluye funciones de memoria y cadenas como memcpy y strlen
#include "stm32f4xx_hal.h" // Incluye los controladores HAL del STM32F4
#include "app.h" // Incluye las declaraciones de app_init() y app_loop()
#include "system.h" // Incluye Error_Handler() y utilidades del sistema
#include "cmd_parser.h" // Incluye cmd_t y cmd_parse() para dividir la línea en palabras
#include "commands.h" // Incluye commands_execute() para ejecutar comandos
#include "pwm.h" // Incluye pwm_init() para configurar la salida PWM en el arranque

#define RX_BLOCK_SIZE 32U // Tamaño de cada bloque RX (A y B); pequeño para partir ráfagas largas
#define TX_BUF_SIZE 256U // Tamaño en bytes de los búferes de transmisión TX
#define LINE_MAX_LEN 63U // Longitud máxima de línea de comando admitida sin contar '\0'

typedef struct { // Agrupa el búfer, tamaño y bandera de estado de cada bloque RX
    uint8_t data[RX_BLOCK_SIZE]; // Búfer donde el DMA escribe los bytes recibidos para este bloque
    volatile uint16_t size; // Cantidad de bytes válidos en el bloque cuando ready es true
    volatile bool ready; // true: el bloque pertenece a app_loop(); false: pertenece al DMA
} rx_block_t; // Nombre del tipo de estructura para cada bloque ping-pong

static UART_HandleTypeDef huart2; // Manejador de configuración y estado de USART2
static DMA_HandleTypeDef hdma_usart2_rx; // Manejador estático de DMA1 Stream 5 (RX); persiste toda la ejecución
static DMA_HandleTypeDef hdma_usart2_tx; // Manejador estático de DMA1 Stream 6 (TX); persiste toda la ejecución

static rx_block_t rx_block[2]; // Los dos bloques de recepción: índice 0 (bloque A) y 1 (bloque B)
static volatile uint8_t rx_dma_index = 0U; // Índice del bloque que el DMA está llenando actualmente
static volatile bool rx_paused = false; // Indica que ambos bloques estaban ocupados y RX quedó en pausa
static volatile uint32_t rx_pause_count = 0U; // Cuenta cuántas veces se pausó RX por falta de bloque libre
static volatile uint32_t rx_error_count = 0U; // Contador de errores de recepción reportados por la HAL
static volatile uint32_t rx_last_error = 0U; // Código del último error UART/DMA reportado

static uint8_t tx_fill[TX_BUF_SIZE]; // Búfer donde app_loop() acumula el texto pendiente de enviar
static uint16_t tx_fill_len = 0U; // Cantidad de bytes ocupados actualmente en tx_fill
static uint8_t tx_dma_buf[TX_BUF_SIZE]; // Búfer estable que lee el DMA mientras transmite por USART2_TX
static volatile bool tx_busy = false; // true mientras hay una transferencia DMA en curso; false si está libre

static char line[LINE_MAX_LEN + 1U]; // Búfer donde se arma la línea actual (+1 para '\0')
static uint16_t line_len = 0U; // Cantidad de caracteres acumulados en la línea actual
static bool line_too_long = false; // Indica que la línea excedió LINE_MAX_LEN antes de llegar Enter

static void uart2_init(void); // Declara la inicialización de la estructura y periférico USART2
static void uart2_start_rx(void); // Declara el arranque de recepción DMA sobre el bloque rx_dma_index
static void uart2_send_bytes(const uint8_t *data, uint16_t length); // Declara el encolado no bloqueante de bytes a tx_fill
static void uart2_send_text(const char *text); // Declara el encolado de una cadena de texto a tx_fill
static void uart2_flush(void); // Declara el envío por DMA de lo acumulado en tx_fill cuando TX está libre
static void line_add_byte(uint8_t new_byte); // Declara el ensamblador de líneas y eco de caracteres
static void line_execute(void); // Declara el parseo y ejecución de la línea completa

/* Runs once at start-up, after the clock and the heartbeat.
   Configures USART2 and its DMA, starts PWM, prints the banner, starts RX. */ // Inicializa USART2, PWM, banner inicial y recepción DMA
void app_init(void) // Función de arranque llamada una vez desde main()
{
    uart2_init(); // Inicializa USART2 y llama a HAL_UART_MspInit() para relojes, pines, DMA y NVIC
    pwm_init(); // Configura TIM3 canal 1 en PA6 (D12) a 1 kHz e inicia el ciclo útil en 0 %
    uart2_send_text("\r\nStage 4: ping-pong reception.\r\n> "); // Encola el banner inicial y el prompt
    uart2_start_rx(); // Inicia la primera recepción DMA hasta IDLE o llenado del bloque inicial
}

/* Runs forever, called from main(). Uses the next block once the DMA has
   finished it, gives it back, and restarts the reception if it was paused. */ // Procesa bloques RX, reporta errores/pausas y dispara el envío TX por DMA
void app_loop(void) // Bucle principal ejecutado continuamente desde main()
{
    static uint8_t read_index = 0U; // Índice del siguiente bloque que app_loop() debe leer (0 -> 1 -> 0...)
    static uint32_t reported_errors = 0U; // Cantidad de errores UART ya notificados por consola
    static uint32_t reported_pauses = 0U; // Cantidad de pausas RX ya notificadas por consola
    char msg[64]; // Búfer temporal para formatear mensajes de error

    /* 1. Use the next block, if the DMA has finished it */ // Entrega cada byte del bloque listo al ensamblador de líneas
    if (rx_block[read_index].ready) { // Comprueba si el bloque read_index ya pertenece a app_loop()
        bool restart_aux; // Guarda localmente si la recepción estaba pausada al liberar el bloque

        for (uint16_t i = 0U; i < rx_block[read_index].size; i++) { // Recorre todos los bytes recibidos en el bloque
            line_add_byte(rx_block[read_index].data[i]); // Entrega el byte i a la lógica de líneas y comandos
        }

        __disable_irq(); // Deshabilita interrupciones para liberar el bloque y leer rx_paused sin carrera
        rx_block[read_index].ready = false; // Devuelve el bloque al lado DMA marcándolo como libre
        restart_aux = rx_paused; // Copia si el callback había pausado la recepción por falta de bloque
        rx_paused = false; // Limpia la bandera de pausa porque ya se liberó este bloque
        __enable_irq(); // Rehabilita las interrupciones tras la sección crítica

        if (restart_aux) { // Si la recepción estaba pausada esperando que se liberara un bloque
            rx_dma_index = read_index; // Asigna el bloque recién liberado como destino del DMA
            uart2_start_rx(); // Reactiva la recepción DMA
        }

        read_index = (uint8_t)(1U - read_index); // Alterna read_index entre 0 (bloque A) y 1 (bloque B)
    }

    /* 2. Report what the interrupts saw */ // Notifica por consola nuevos errores o pausas de recepción
    if (rx_error_count != reported_errors) { // Comprueba si ocurrió un nuevo error UART/DMA
        reported_errors = rx_error_count; // Actualiza el número de errores ya reportados
        (void)snprintf(msg, sizeof msg, // Formatea el mensaje con el código hexadecimal del error
                       "\r\n[uart error 0x%02lX, reception restarted]\r\n", // Texto del aviso de error
                       (unsigned long)rx_last_error); // Inserta el código del último error
        uart2_send_text(msg); // Encola el mensaje de error para enviarlo por DMA
    }

    if (rx_pause_count != reported_pauses) { // Comprueba si hubo una nueva pausa por tener ambos bloques ocupados
        reported_pauses = rx_pause_count; // Actualiza el número de pausas ya reportadas
        uart2_send_text("\r\n[reception paused: both blocks busy, data lost]\r\n"); // Encola el aviso de pausa y pérdida
    }

    /* 3. Start sending the text that is waiting */ // Inicia una transferencia DMA si hay datos en tx_fill y TX está libre
    uart2_flush(); // Copia tx_fill a tx_dma_buf y arranca HAL_UART_Transmit_DMA() si corresponde
}

/* Interrupt side */ // Manejadores de interrupción y callbacks sobrescritos de la HAL

/* Interrupt handler of USART2: the IDLE line and reception errors arrive here. */ // Atiende interrupciones de USART2 (IDLE, errores y fin de transmisión)
void USART2_IRQHandler(void) // Entrada en la tabla de vectores para USART2
{
    HAL_UART_IRQHandler(&huart2); // Delega el manejo de la interrupción al driver HAL UART
}

/* Interrupt handler of DMA1 stream 5: "buffer full" (TC) and DMA errors arrive here.
   Without it, the HAL never learns that the DMA has finished. */ // Atiende interrupciones del stream DMA de recepción (DMA1 Stream 5)
void DMA1_Stream5_IRQHandler(void) // Entrada en la tabla de vectores para DMA1 Stream 5
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx); // Delega el manejo de la interrupción al driver HAL DMA
}

/* Interrupt handler of DMA1 stream 6: the TX stream reports its progress here. */ // Atiende interrupciones del stream DMA de transmisión (DMA1 Stream 6)
void DMA1_Stream6_IRQHandler(void) // Entrada en la tabla de vectores para DMA1 Stream 6
{
    HAL_DMA_IRQHandler(&hdma_usart2_tx); // Delega el manejo de la interrupción al driver HAL DMA
}

/* Called by HAL_UART_Init() just before it writes the USART registers.
   We write our own version because the HAL defines this function as weak.
   It prepares everything around USART2: clocks, pins, DMA stream and NVIC. */ // Configura relojes, pines AF7, streams DMA RX/TX y prioridades NVIC
void HAL_UART_MspInit(UART_HandleTypeDef *huart) // Hook ejecutado automáticamente dentro de HAL_UART_Init()
{
    GPIO_InitTypeDef gpio = {0}; // Estructura de configuración GPIO inicializada a cero

    if (huart->Instance != USART2) { // Verifica que este MSP corresponda a USART2
        return; // Sale sin tocar otros periféricos
    }

    /* 1. Clocks: USART2, its pins (GPIOA) and the DMA controller (DMA1) */ // Habilita los relojes antes de escribir registros
    __HAL_RCC_USART2_CLK_ENABLE(); // Enciende el reloj de USART2 en APB1
    __HAL_RCC_GPIOA_CLK_ENABLE(); // Enciende el reloj de GPIOA para los pines PA2 y PA3
    __HAL_RCC_DMA1_CLK_ENABLE(); // Enciende el reloj de DMA1 antes de inicializar sus streams

    /* 2. Pins: PA2=TX, PA3=RX, both handed to USART2 through AF7 */ // Configura PA2 (TX) y PA3 (RX) en función alternativa AF7
    gpio.Pin = GPIO_PIN_2 | GPIO_PIN_3; // Selecciona los pines PA2 y PA3
    gpio.Mode = GPIO_MODE_AF_PP; // Modo función alternativa push-pull
    gpio.Pull = GPIO_PULLUP; // Pull-up para mantener la línea en reposo en nivel alto
    gpio.Speed = GPIO_SPEED_FREQ_HIGH; // Alta velocidad para la señal UART
    gpio.Alternate = GPIO_AF7_USART2; // Asigna la función alternativa 7 (USART2)
    HAL_GPIO_Init(GPIOA, &gpio); // Aplica la configuración a los pines en GPIOA

    /* 3. DMA: stream 5, channel 4 is the request line of USART2_RX */ // Configura DMA1 Stream 5 Canal 4 para recepción USART2_RX
    hdma_usart2_rx.Instance = DMA1_Stream5; // Selecciona el Stream 5 de DMA1
    hdma_usart2_rx.Init.Channel = DMA_CHANNEL_4; // Selecciona el Canal 4 (USART2_RX)
    hdma_usart2_rx.Init.Direction = DMA_PERIPH_TO_MEMORY; // Copia desde el registro de datos de USART2 a memoria
    hdma_usart2_rx.Init.PeriphInc = DMA_PINC_DISABLE; // Mantiene fija la dirección del registro del periférico
    hdma_usart2_rx.Init.MemInc = DMA_MINC_ENABLE; // Incrementa la dirección en memoria en cada byte
    hdma_usart2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE; // Lectura de 1 byte desde el periférico
    hdma_usart2_rx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE; // Escritura de 1 byte en memoria
    hdma_usart2_rx.Init.Mode = DMA_NORMAL; // Modo normal: se detiene al completar o en IDLE hasta rearmarse
    hdma_usart2_rx.Init.Priority = DMA_PRIORITY_HIGH; // Prioridad alta para la recepción
    hdma_usart2_rx.Init.FIFOMode = DMA_FIFOMODE_DISABLE; // Deshabilita el FIFO del stream DMA
    if (HAL_DMA_Init(&hdma_usart2_rx) != HAL_OK) { // Inicializa el stream RX y comprueba el resultado
        Error_Handler(); // Detiene el sistema si falla HAL_DMA_Init() del stream RX
    }
    __HAL_LINKDMA(huart, hdmarx, hdma_usart2_rx); // Vincula el manejador DMA RX al manejador UART

    /* 3b. DMA for TX: stream 6, channel 4 is the request line of USART2_TX */ // Configura DMA1 Stream 6 Canal 4 para transmisión USART2_TX
    hdma_usart2_tx.Instance = DMA1_Stream6; // Selecciona el Stream 6 de DMA1
    hdma_usart2_tx.Init.Channel = DMA_CHANNEL_4; // Selecciona el Canal 4 (USART2_TX)
    hdma_usart2_tx.Init.Direction = DMA_MEMORY_TO_PERIPH; // Copia desde memoria (tx_dma_buf) hacia USART2
    hdma_usart2_tx.Init.PeriphInc = DMA_PINC_DISABLE; // Mantiene fija la dirección del registro del periférico
    hdma_usart2_tx.Init.MemInc = DMA_MINC_ENABLE; // Avanza por el búfer de memoria byte a byte
    hdma_usart2_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE; // Escritura de 1 byte hacia el periférico
    hdma_usart2_tx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE; // Lectura de 1 byte desde memoria
    hdma_usart2_tx.Init.Mode = DMA_NORMAL; // Modo normal: finaliza al enviar todos los bytes indicados
    hdma_usart2_tx.Init.Priority = DMA_PRIORITY_LOW; // Prioridad baja para TX respecto a la recepción
    hdma_usart2_tx.Init.FIFOMode = DMA_FIFOMODE_DISABLE; // Deshabilita el FIFO del stream DMA
    if (HAL_DMA_Init(&hdma_usart2_tx) != HAL_OK) { // Inicializa el stream TX y comprueba el resultado
        Error_Handler(); // Detiene el sistema si falla HAL_DMA_Init() del stream TX
    }
    __HAL_LINKDMA(huart, hdmatx, hdma_usart2_tx); // Vincula el manejador DMA TX al manejador UART

    /* 4. NVIC: the DMA stream (TC) and USART2 (IDLE, errors) */ // Configura y habilita las interrupciones en el NVIC
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 2, 0); // Prioridad 2 para DMA1 Stream 5 (RX)
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn); // Habilita la interrupción de DMA1 Stream 5 en NVIC
    HAL_NVIC_SetPriority(DMA1_Stream6_IRQn, 2, 0); // Prioridad 2 para DMA1 Stream 6 (TX)
    HAL_NVIC_EnableIRQ(DMA1_Stream6_IRQn); // Habilita la interrupción de DMA1 Stream 6 en NVIC
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0); // Prioridad 2 para USART2 (más urgente que heartbeat en 3)
    HAL_NVIC_EnableIRQ(USART2_IRQn); // Habilita la interrupción de USART2 en NVIC
}

/* Called by the HAL, inside an interrupt, when a block has arrived (IDLE or TC).
   We write our own version because the HAL defines this function as __weak.
   It hands the full block to app_loop() and receives into the other one, if free. */ // Entrega el bloque lleno a app_loop() y cambia al otro bloque si está libre
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size) // Callback invocado por la HAL al terminar un bloque RX
{
    if ((huart->Instance == USART2) && // Comprueba que el evento provenga de USART2
        (HAL_UARTEx_GetRxEventType(huart) != HAL_UART_RXEVENT_HT)) { // Ignora eventos HT por si llegaran
        uint8_t filled_index = rx_dma_index; // Índice del bloque que el DMA acaba de completar
        uint8_t other_index = (uint8_t)(1U - filled_index); // Índice del bloque alterno (0 <-> 1)

        rx_block[filled_index].size = Size; // Registra cuántos bytes se recibieron en este bloque
        rx_block[filled_index].ready = true; // Marca el bloque como listo para que lo consuma app_loop()

        if (!rx_block[other_index].ready) { // Si el otro bloque está libre
            rx_dma_index = other_index; // Cambia el destino del DMA al otro bloque
            uart2_start_rx(); // Rearma de inmediato la recepción DMA en other_index
        } else { // Si ambos bloques están ocupados al mismo tiempo
            rx_paused = true; // Pausa la recepción para no sobrescribir datos
            rx_pause_count++; // Incrementa el contador de pausas para reportarlo en app_loop()
        }
    }
}

/* Called by the HAL, inside an interrupt, when the last byte has left USART2.
   We write our own version because the HAL defines this function as __weak.
   It frees the transmission, so uart2_flush() can send the next text. */ // Marca tx_busy en false cuando termina una transmisión DMA
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart) // Callback invocado por la HAL al completar el envío por UART
{
    if (huart->Instance == USART2) { // Verifica que corresponda a USART2
        tx_busy = false; // Libera el canal TX para que uart2_flush() pueda enviar el siguiente bloque
    }
}

/* Called by the HAL, inside an interrupt, when USART2 or its DMA reports an error.
   We write our own version because the HAL defines this function as __weak.
   In DMA mode every error stops the reception, so it records the error and restarts. */ // Registra errores, libera TX si quedó lista y rearma RX si no está pausada
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) // Callback invocado por la HAL ante errores UART o DMA
{
    if (huart->Instance == USART2) { // Verifica que el error pertenezca a USART2
        rx_last_error = HAL_UART_GetError(huart); // Guarda el código del último error ocurrido
        rx_error_count++; // Incrementa el contador de errores para reportarlo en app_loop()
        if (huart->gState == HAL_UART_STATE_READY) { // Si el estado general de TX volvió a READY tras el error
            tx_busy = false; // Libera tx_busy para que la transmisión no quede bloqueada
        }
        if (!rx_paused) { // Solo rearma RX si la recepción no está pausada por falta de bloque libre
            uart2_start_rx(); // Reinicia la recepción DMA sobre rx_dma_index
        }
    }
}

/* Private functions */ // Funciones auxiliares de transporte, transmisión DMA y líneas

/* Fills the USART2 handle and calls HAL_UART_Init(). Clocks, pins, DMA and NVIC
   are now set up by HAL_UART_MspInit(), which HAL_UART_Init() calls by itself. */ // Configura USART2 a 115200 8N1 e inicializa el periférico
static void uart2_init(void) // Inicializa huart2 y ejecuta HAL_UART_Init()
{
    huart2.Instance = USART2; // Selecciona USART2
    huart2.Init.BaudRate = 115200U; // Configura velocidad de 115200 baudios
    huart2.Init.WordLength = UART_WORDLENGTH_8B; // 8 bits de datos por trama
    huart2.Init.StopBits = UART_STOPBITS_1; // 1 bit de parada (8N1)
    huart2.Init.Parity = UART_PARITY_NONE; // Sin paridad (8N1)
    huart2.Init.Mode = UART_MODE_TX_RX; // Habilita transmisión y recepción
    huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE; // Sin control de flujo hardware
    huart2.Init.OverSampling = UART_OVERSAMPLING_16; // Sobremuestreo estándar de 16 muestras por bit
    if (HAL_UART_Init(&huart2) != HAL_OK) { // Inicializa USART2 (y llama antes a HAL_UART_MspInit)
        Error_Handler(); // Detiene el sistema si falla HAL_UART_Init()
    }
}

/* Starts a DMA reception into block rx_dma_index, ending at an IDLE line or
   when the block is full. The HAL also turns on HT; we turn it off. */ // Arma ReceiveToIdle_DMA en el bloque activo y apaga el evento HT
static void uart2_start_rx(void) // Inicia recepción DMA hasta IDLE o llenado de RX_BLOCK_SIZE
{
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart2, rx_block[rx_dma_index].data, // Inicia recepción DMA en el bloque actual
                                     RX_BLOCK_SIZE) == HAL_OK) { // Verifica que el inicio haya sido aceptado
        __HAL_DMA_DISABLE_IT(&hdma_usart2_rx, DMA_IT_HT); // Desactiva la interrupción de medio búfer (HT)
    }
}

/* Adds bytes to the text waiting to be sent, and returns at once.
   If they do not fit, the whole piece is dropped: nothing waits, nothing is cut. */ // Copia bytes a tx_fill si hay espacio disponible y retorna de inmediato
static void uart2_send_bytes(const uint8_t *data, uint16_t length) // Encola bytes para envío posterior por DMA
{
    if (length > (TX_BUF_SIZE - tx_fill_len)) { // Comprueba si el bloque cabe en el espacio libre de tx_fill
        return; // Descarta el fragmento completo si no cabe para no truncar ni bloquear
    }
    memcpy(&tx_fill[tx_fill_len], data, length); // Copia los bytes al final de tx_fill
    tx_fill_len = (uint16_t)(tx_fill_len + length); // Actualiza la cantidad de bytes acumulados en tx_fill
}

/* Adds a C string to the text waiting to be sent (see uart2_send_bytes()). */ // Encola una cadena terminada en '\0' usando uart2_send_bytes()
static void uart2_send_text(const char *text) // Envía un string de C a la cola de transmisión DMA
{
    uart2_send_bytes((const uint8_t *)text, (uint16_t)strlen(text)); // Pasa el puntero y la longitud en uint16_t
}

/* Called at the end of every app_loop(). If the DMA is free and text is waiting,
   copies it to tx_dma_buf and starts the DMA, so app_loop() can keep adding text. */ // Transfiere tx_fill a tx_dma_buf y lanza HAL_UART_Transmit_DMA()
static void uart2_flush(void) // Inicia el envío DMA si la transmisión está libre y hay bytes pendientes
{
    if ((!tx_busy) && (tx_fill_len > 0U)) { // Verifica que no haya un envío en curso y que haya datos por enviar
        memcpy(tx_dma_buf, tx_fill, tx_fill_len); // Copia los bytes pendientes a tx_dma_buf para protegerlos durante el DMA
        tx_busy = true; // Marca TX como ocupado antes de arrancar el DMA (evita carrera si termina rápido)
        if (HAL_UART_Transmit_DMA(&huart2, tx_dma_buf, tx_fill_len) == HAL_OK) { // Inicia la transmisión DMA
            tx_fill_len = 0U; // Vacía tx_fill porque sus datos ya pasaron a tx_dma_buf
        } else { // Si la HAL no pudo iniciar la transferencia DMA
            tx_busy = false; // Libera tx_busy para reintentar en la siguiente iteración de app_loop()
        }
    }
}

/* Adds one received byte to the line being typed, and echoes it.
   Enter (\r, \n or \r\n) ends the line and runs line_execute(). */ // Acumula bytes en line[], maneja \r/\n/\r\n, hace eco y ejecuta al terminar
static void line_add_byte(uint8_t new_byte) // Procesa un byte entrante dentro de la línea de comandos
{
    static uint8_t previous_byte = 0U; // Recuerda el byte anterior para detectar secuencias \r\n

    if ((new_byte == '\n') && (previous_byte == '\r')) { // Si es el '\n' que sigue a un '\r' ya procesado
        previous_byte = new_byte; // Actualiza previous_byte
        return; // Ignora el segundo byte de "\r\n" para no ejecutar una línea vacía extra
    }
    previous_byte = new_byte; // Guarda el byte actual como previo para el próximo carácter

    if ((new_byte == '\r') || (new_byte == '\n')) { // Si llegó fin de línea con CR o LF
        uart2_send_text("\r\n"); // Encola un salto de línea completo en el terminal
        line_execute(); // Procesa y ejecuta el comando acumulado en line[]
        uart2_send_text("> "); // Encola el prompt listo para el siguiente comando
    } else if (line_len < LINE_MAX_LEN) { // Si aún queda espacio en el búfer de línea
        line[line_len] = (char)new_byte; // Guarda el carácter en la posición actual de line[]
        line_len++; // Incrementa la longitud de la línea acumulada
        uart2_send_bytes(&new_byte, 1U); // Encola el eco del carácter recibido mediante DMA
    } else { // Si se superó LINE_MAX_LEN
        line_too_long = true; // Marca la línea como demasiado larga y sigue descartando hasta Enter
    }
}

/* Turns the finished line into a C string, parses it and runs the command,
   then empties the line for the next one. Empty lines are ignored. */ // Cierra la línea con '\0', la parsea, ejecuta el comando y limpia el búfer
static void line_execute(void) // Ejecuta el comando contenido en line[] y prepara el siguiente ciclo
{
    cmd_t cmd; // Estructura donde cmd_parse() guarda comando y argumentos
    char reply[96]; // Búfer para la respuesta generada por commands_execute()

    if (line_too_long) { // Si la línea superó el límite permitido
        uart2_send_text("error: line too long\r\n"); // Encola el mensaje de error por línea demasiado larga
    } else { // Si la línea entró dentro de LINE_MAX_LEN
        line[line_len] = '\0'; // Coloca el terminador nulo para formar una cadena de C válida
        if (cmd_parse(line, &cmd)) { // Divide la línea en palabras; retorna false si estaba vacía
            commands_execute(&cmd, reply, sizeof reply); // Ejecuta el comando y escribe la respuesta en reply
            uart2_send_text(reply); // Encola la respuesta del comando para enviarla por DMA
            uart2_send_text("\r\n"); // Encola el retorno de carro y salto de línea tras la respuesta
        }
    }

    line_len = 0U; // Reinicia la longitud de línea para comenzar la siguiente desde cero
    line_too_long = false; // Limpia la bandera de línea larga para la siguiente entrada
}