/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
#ifndef ADXL345_H
#define ADXL345_H

#include <stdint.h>

#define ADXL_ODR_HZ 800U                  // limite recomendado por I2C a 400 kHz
#define ADXL_DIR   0x53                     // dirección I2C con SDO a GND

uint8_t adxl_init(void);                                    // 0 = ok, 1 = no responde
uint8_t adxl_leer(int16_t *x, int16_t *y, int16_t *z);      // 0 = ok; leer también baja INT1
uint8_t adxl_int(uint8_t activar);                          // 1 = habilita, 0 = apaga; retorno 0 = ok
uint8_t adxl_hay_dato(void);                                // 1 si la ISR avisó; consume la bandera

uint32_t adxl_get_interrupciones(void);                   // cuenta flancos EXTI durante la captura

#endif
