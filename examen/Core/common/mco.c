/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
/* MCO1 (PA8): saca al pin una señal interna del micro (HSI, LSE o PLL) con preescaler 1..5 */


/* ---------- Librerías ---------- */
#include "stm32f4xx_hal.h"                  // HAL: RCC
#include "mco.h"                            // interfaz pública de este módulo

/* ---------- Variables privadas ---------- */
static uint8_t mco_fuente = MCO_PLL;        // fuente actual
static uint8_t mco_div    = 5;              // preescaler actual (100 MHz / 5 = 20 MHz: seguro para el pin)


/* Función privada                                       */

// aplica la fuente y el preescaler actuales al registro RCC_CFGR (la HAL también configura PA8 como AF0)
static void mco_aplicar(void)
{
    uint32_t src, div;

    switch (mco_fuente) {                               // fuente de MCO1
        case MCO_HSI: src = RCC_MCO1SOURCE_HSI;    break;
        case MCO_LSE: src = RCC_MCO1SOURCE_LSE;    break;
        default:      src = RCC_MCO1SOURCE_PLLCLK; break;
    }
    switch (mco_div) {                                  // preescaler de MCO1
        case 2:  div = RCC_MCODIV_2; break;
        case 3:  div = RCC_MCODIV_3; break;
        case 4:  div = RCC_MCODIV_4; break;
        case 5:  div = RCC_MCODIV_5; break;
        default: div = RCC_MCODIV_1; break;
    }
    HAL_RCC_MCOConfig(RCC_MCO1, src, div);              // configura PA8 y el multiplexor de MCO1
}


/* Funciones públicas                                    */

void mco_init(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();                         // reloj del bloque de energía
    HAL_PWR_EnableBkUpAccess();                         // permite escribir el registro del LSE (dominio de respaldo)
    __HAL_RCC_LSE_CONFIG(RCC_LSE_ON);                   // enciende el cristal de 32.768 kHz SIN esperar: tarda y no debe frenar el arranque

    mco_aplicar();                                      // MCO1 queda activo desde el arranque
}

uint8_t mco_set_fuente(uint8_t fuente)
{
    if ((fuente == MCO_LSE) && !__HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY)) {   // el LSE solo se acepta si ya está listo
        return 1;
    }
    mco_fuente = fuente;
    mco_aplicar();
    return 0;
}

void mco_set_div(uint8_t div)
{
    if ((div >= 1) && (div <= 5)) {                     // el hardware solo admite /1 a /5
        mco_div = div;
        mco_aplicar();
    }
}

const char *mco_nombre_fuente(void)
{
    switch (mco_fuente) {
        case MCO_HSI: return "HSI";
        case MCO_LSE: return "LSE";
        default:      return "PLL";
    }
}

uint8_t mco_get_div(void)
{
    return mco_div;
}
