/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN */
#ifndef SERVO_H
#define SERVO_H

#include <stdint.h>

uint8_t servo_init(void);                       // 0 = PWM inicializado; 1 = error
uint8_t servo_set_angulo(uint16_t angulo);      // guarda un angulo entre 0 y 180 grados
uint8_t servo_set_activo(uint8_t activo);       // 1 = envia pulsos; 0 = deja la salida en bajo
uint16_t servo_get_angulo(void);                // ultimo angulo ordenado (no es una medicion)
uint16_t servo_get_pulso(void);                 // ancho de pulso ordenado, en microsegundos (0 si apagado)
uint8_t servo_get_activo(void);                 // estado de la salida PWM

#endif
