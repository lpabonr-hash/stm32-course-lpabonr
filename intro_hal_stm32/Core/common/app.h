/*en esta ruta es donde se crean las firmas para que main.c y app.c
compartan el mismo contrato */
#ifndef APP_H
#define APP_H

void app_init(void); //configura el hardware propio de la etapa (ej. UART,DMA, o PWM) una sola vez tras arrancar reloj y heartbeat.
void app_loop(void); //ejecuta la logica continua de la etapa (recepcion, comandos, etc) dentro del bucle infinito de main.c. Se ejecuta cada vez que el heartbeat genera un tick.
#endif