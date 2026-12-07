/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/* base inicial sin UART; solo verifica el selector de Cmake y el parpadeo base.*/
#include "app.h"

void app_init(void)
{
    /*Sin perifericos extra en esta etapa: reloj y heartbeat ya arrancaron en main.c */
}
void app_loop(void)
{
    /*Sin trabajo en el bucle principal: el parpadeo de LD2 ocurre por interrupcion de TIM2.*/
}