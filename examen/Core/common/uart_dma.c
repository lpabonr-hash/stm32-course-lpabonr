/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
/* UART2 con DMA: recepción por línea IDLE y transmisión por DMA (puerto serial virtual del ST-LINK) */


/* ---------- Librerías ---------- */
#include "stm32f4xx_hal.h"                  // HAL: UART, DMA, GPIO
#include "uart_dma.h"                       // interfaz pública de este módulo
#include "system.h"                         // Error_Handler()
#include <string.h>                         // memcpy, strlen

/* ---------- Variables privadas ---------- */
static UART_HandleTypeDef huart2;           // handle del USART2
static DMA_HandleTypeDef  hdma_usart2_rx;   // DMA1 Stream5 canal 4: USART2_RX
static DMA_HandleTypeDef  hdma_usart2_tx;   // DMA1 Stream6 canal 4: USART2_TX

static uint8_t           rx_dma[UART_RX_TAM];       // lo que deposita la DMA
static char              linea[UART_LINEA_TAM];     // línea acumulada hasta recibir CR o LF
static volatile uint16_t linea_len = 0;             // caracteres acumulados
static volatile bool     flag_cmd = false;          // true cuando la línea está completa
static char              tx_buf[UART_TX_TAM];       // buffer que lee la DMA al transmitir
static volatile bool     tx_ocupado = false;        // true mientras la DMA transmite

/* ---------- Prototipos privados ---------- */
static void uart_rx_iniciar(void);


/* Inicialización                                        */

void uart_dma_init(void)
{
    huart2.Instance          = USART2;                  // periférico
    huart2.Init.BaudRate     = 115200;                  // velocidad
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;      // 8 bits de datos
    huart2.Init.StopBits     = UART_STOPBITS_1;         // 1 bit de parada
    huart2.Init.Parity       = UART_PARITY_NONE;        // sin paridad
    huart2.Init.Mode         = UART_MODE_TX_RX;         // transmite y recibe
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;     // sin control de flujo
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;    // sobremuestreo estándar
    if (HAL_UART_Init(&huart2) != HAL_OK) {             // llama a HAL_UART_MspInit (abajo) y configura el USART
        Error_Handler();
    }
    uart_rx_iniciar();                                  // deja la recepción escuchando
}

// pines, DMA y NVIC del USART2: la HAL llama a esta función dentro de HAL_UART_Init
void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef gpio = {0};

    if (huart->Instance != USART2) {                    // este módulo solo atiende el USART2
        return;
    }

    __HAL_RCC_USART2_CLK_ENABLE();                      // reloj del USART2
    __HAL_RCC_GPIOA_CLK_ENABLE();                       // reloj del puerto A (PA2, PA3)
    __HAL_RCC_DMA1_CLK_ENABLE();                        // reloj de la DMA1

    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3;           // PA2 = TX, PA3 = RX
    gpio.Mode      = GPIO_MODE_AF_PP;                   // función alterna push-pull
    gpio.Pull      = GPIO_NOPULL;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART2;                   // AF7 = USART2
    HAL_GPIO_Init(GPIOA, &gpio);

    /* --- DMA de recepción: periférico -> memoria --- */
    hdma_usart2_rx.Instance                 = DMA1_Stream5;
    hdma_usart2_rx.Init.Channel             = DMA_CHANNEL_4;            // canal 4 = USART2_RX
    hdma_usart2_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;
    hdma_usart2_rx.Init.PeriphInc           = DMA_PINC_DISABLE;         // la dirección del DR no cambia
    hdma_usart2_rx.Init.MemInc              = DMA_MINC_ENABLE;          // avanza por el buffer
    hdma_usart2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart2_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma_usart2_rx.Init.Mode                = DMA_NORMAL;               // una pasada y se detiene
    hdma_usart2_rx.Init.Priority            = DMA_PRIORITY_LOW;
    hdma_usart2_rx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&hdma_usart2_rx) != HAL_OK) {
        Error_Handler();
    }
    __HAL_LINKDMA(huart, hdmarx, hdma_usart2_rx);       // enlaza la DMA al handle del UART

    /* --- DMA de transmisión: memoria -> periférico --- */
    hdma_usart2_tx.Instance                 = DMA1_Stream6;
    hdma_usart2_tx.Init.Channel             = DMA_CHANNEL_4;            // canal 4 = USART2_TX
    hdma_usart2_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;
    hdma_usart2_tx.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_usart2_tx.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_usart2_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart2_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma_usart2_tx.Init.Mode                = DMA_NORMAL;
    hdma_usart2_tx.Init.Priority            = DMA_PRIORITY_LOW;
    hdma_usart2_tx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&hdma_usart2_tx) != HAL_OK) {
        Error_Handler();
    }
    __HAL_LINKDMA(huart, hdmatx, hdma_usart2_tx);

    /* --- Interrupciones en el NVIC --- */
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 1, 0);      // DMA RX
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
    HAL_NVIC_SetPriority(DMA1_Stream6_IRQn, 1, 0);      // DMA TX
    HAL_NVIC_EnableIRQ(DMA1_Stream6_IRQn);
    HAL_NVIC_SetPriority(USART2_IRQn, 1, 0);            // línea IDLE y errores
    HAL_NVIC_EnableIRQ(USART2_IRQn);
}


/* Recepción                                             */

// arranca la DMA de recepción: termina cuando la línea queda en silencio (IDLE) o se llena el buffer
static void uart_rx_iniciar(void)
{
    HAL_UARTEx_ReceiveToIdle_DMA(&huart2, rx_dma, UART_RX_TAM);     // recibe hasta IDLE
    __HAL_DMA_DISABLE_IT(&hdma_usart2_rx, DMA_IT_HT);               // sin interrupción de media transferencia
}

bool uart_hay_comando(void)
{
    return flag_cmd;                                    // la FSM consulta esta bandera
}

// entrega la línea al llamador, la borra y vuelve a escuchar
void uart_leer_comando(char *destino, uint16_t max)
{
    strncpy(destino, linea, max - 1U);                  // copia la línea recibida
    destino[max - 1U] = '\0';                           // asegura el fin de cadena
    linea_len = 0;                                      // buffer de línea vacío
    flag_cmd  = false;                                  // comando atendido
    uart_rx_iniciar();                                  // rearma la recepción
}

// la HAL llama esto (dentro de la interrupción) cuando hubo IDLE o se llenó el buffer
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    uint16_t i;

    if (huart->Instance != USART2) {
        return;
    }
    for (i = 0; i < Size; i++) {                        // acumula lo recibido en la línea
        if (linea_len < (UART_LINEA_TAM - 1U)) {
            linea[linea_len++] = (char) rx_dma[i];
        }
    }
    if ((Size > 0 && (rx_dma[Size - 1U] == '\n' || rx_dma[Size - 1U] == '\r'))
        || (linea_len >= (UART_LINEA_TAM - 1U))) {      // la línea terminó (CR/LF) o se llenó
        linea[linea_len] = '\0';
        flag_cmd = true;                                // aviso corto a la FSM
    } else {
        uart_rx_iniciar();                              // línea incompleta: sigue escuchando
    }
}

// si ocurre un error del UART (overrun, ruido) se reinicia la recepción
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        tx_ocupado = false;
        linea_len  = 0;
        uart_rx_iniciar();
    }
}


/* Transmisión                                           */

bool uart_tx_libre(void)
{
    return !tx_ocupado;
}

void uart_print(const char *texto)
{
    uint16_t n = (uint16_t) strlen(texto);
    uint32_t t0 = HAL_GetTick();

    if (n > UART_TX_TAM) {
        n = UART_TX_TAM;                                // recorta si es demasiado largo
    }
    while (tx_ocupado && ((HAL_GetTick() - t0) < 200U)) {   // espera la transmisión anterior (máx. 200 ms)
    }
    memcpy(tx_buf, texto, n);                           // copia al buffer que lee la DMA
    tx_ocupado = true;
    if (HAL_UART_Transmit_DMA(&huart2, (uint8_t *) tx_buf, n) != HAL_OK) {
        tx_ocupado = false;                             // si no arrancó, no queda bloqueado
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)     // la HAL avisa que la DMA terminó de enviar
{
    if (huart->Instance == USART2) {
        tx_ocupado = false;
    }
}


/* Interrupciones (cortas: solo delegan en la HAL)       */

void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);
}

void DMA1_Stream5_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx);
}

void DMA1_Stream6_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_tx);
}
