/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
#ifndef I2C_BUS_H
#define I2C_BUS_H

#include <stdint.h>
#include "stm32f4xx_hal.h"

void              i2c_bus_init(void);                           // I2C1 en PB8 (SCL) y PB9 (SDA), 400 kHz
void              i2c_bus_velocidad(uint32_t hz);               // cambia la velocidad (100000 o 400000)
HAL_StatusTypeDef i2c_bus_escribir(uint8_t dir, uint8_t reg, const uint8_t *dato, uint16_t n);
HAL_StatusTypeDef i2c_bus_leer(uint8_t dir, uint8_t reg, uint8_t *dato, uint16_t n);
HAL_StatusTypeDef i2c_bus_probar(uint8_t dir);                  // HAL_OK si alguien responde en esa dirección

#endif
