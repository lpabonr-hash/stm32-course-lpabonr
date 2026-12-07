/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
#ifndef APP_H
#define APP_H

void app_init(void);                        // se llama una vez, con el reloj y el heartbeat ya en marcha
void app_loop(void);                        // se llama para siempre desde el while (1) de main()

#endif
