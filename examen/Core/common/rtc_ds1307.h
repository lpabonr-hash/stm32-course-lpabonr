/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
#ifndef RTC_DS1307_H
#define RTC_DS1307_H

#include <stdint.h>

#define RTC_DIR   0x68                      // dirección I2C del DS1307

typedef struct {
    uint8_t seg, min, hora;                 // en binario (ya convertidos desde BCD)
    uint8_t dia_sem, dia, mes, anio;        // dia_sem 1..7 (1 = domingo), anio 0..99
    uint8_t detenido;                       // bit CH del DS1307: 1 = reloj detenido
} rtc_hora_t;

uint8_t rtc_leer(rtc_hora_t *t);                            // 0 = ok
uint8_t rtc_set_hora(uint8_t h, uint8_t m, uint8_t s);      // 0 = ok
uint8_t rtc_set_fecha(uint8_t d, uint8_t m, uint8_t a);     // 0 = ok

#endif
