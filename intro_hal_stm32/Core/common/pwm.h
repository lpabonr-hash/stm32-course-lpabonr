/*     una salida PWM (TIM3 CH1)   */

/*                 Guarda de inclusión                 */
#ifndef PWM_H                       // si PWM_H aún no está definido, procesa este archivo
#define PWM_H                       // lo define, para que no se incluya dos veces

/*                Librerías necesarias                */
#include <stdbool.h>                // tipo bool y valores true / false
#include <stdint.h>                 // tipos de ancho fijo: uint32_t, etc.

/*                 Funciones públicas                 */
void     pwm_init(void);                    // configura TIM3 canal 1 en PA6 (D12 de Arduino) a 1 kHz; arranca con 0 % de ciclo de trabajo
bool     pwm_set_duty(uint32_t percent);    // fija el ciclo de trabajo de 0 a 100 %; devuelve false si el PWM aún no se inició
uint32_t pwm_get_duty(void);                // devuelve el ciclo de trabajo actual en porcentaje

#endif                              // fin de la guarda de inclusión