/* Interfaz del sistema: declara el ajuste de reloj y el freno de emergencia si algo falla*/
#ifndef SYSTEM_H
#define SYSTEM_H

void SystemClock_Config(void); //frecuencias de reloj del microcontrolador antes de arrancar los perifericos
void Error_Handler(void); //corta las interrupciones y queda atrapado aqui si algo falla  para congelar el led

#endif