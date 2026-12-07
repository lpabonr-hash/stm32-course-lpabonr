/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
#ifndef UART_DMA_H
#define UART_DMA_H

#include <stdint.h>
#include <stdbool.h>

#define UART_RX_TAM      64U                // buffer de la DMA de recepción
#define UART_LINEA_TAM   64U                // máximo de caracteres de un comando
#define UART_TX_TAM      128U               // máximo de caracteres por transmisión

void uart_dma_init(void);                               // USART2 a 115200 con DMA en TX y RX
void uart_print(const char *texto);                     // envía un texto por DMA (espera si hay otro en curso)
bool uart_tx_libre(void);                               // true si la DMA de TX está libre
bool uart_hay_comando(void);                            // true si llegó una línea completa
void uart_leer_comando(char *destino, uint16_t max);    // copia la línea, la borra y rearma la recepción

#endif
