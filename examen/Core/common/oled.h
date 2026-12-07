/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
#ifndef OLED_H
#define OLED_H

#include <stdint.h>

#define OLED_DIR   0x3C                     // dirección I2C del SSD1306 (algunos módulos usan 0x3D)

uint8_t oled_init(void);                                            // 0 = ok
void    oled_borrar(void);                                          // limpia el framebuffer
void    oled_texto(uint8_t fila, uint8_t col, const char *texto);   // fila 0..7, columna en caracteres (6 px c/u)
uint8_t oled_actualizar(void);                                      // envía framebuffer; 0 = ok, 1 = error

#endif
