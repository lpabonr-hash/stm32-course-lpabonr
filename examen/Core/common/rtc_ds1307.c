/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
/* RTC DS1307 (módulo Tiny RTC) por I2C: los datos van en BCD y el chip solo admite 100 kHz */


/* ---------- Librerías ---------- */
#include "rtc_ds1307.h"                     // interfaz pública de este módulo
#include "i2c_bus.h"                        // lectura y escritura por I2C

/* ---------- Registros ---------- */
#define RTC_REG_SEGUNDOS   0x00             // 0x00 seg (bit 7 = CH), 0x01 min, 0x02 hora
#define RTC_REG_DIA_SEM    0x03             // 0x03 día de la semana, 0x04 día, 0x05 mes, 0x06 año

#define I2C_RAPIDO   400000U                // velocidad normal del bus (OLED y ADXL345)
#define I2C_LENTO    100000U                // velocidad que admite el DS1307


/* Conversiones y fecha                                  */

static uint8_t bcd2bin(uint8_t b) { return (uint8_t) (((b >> 4) * 10U) + (b & 0x0FU)); }   // 0x25 -> 25
static uint8_t bin2bcd(uint8_t b) { return (uint8_t) (((b / 10U) << 4) | (b % 10U)); }     // 25 -> 0x25

// día de la semana 1..7 (1 = domingo) con la fórmula de Sakamoto
static uint8_t dia_semana(uint8_t d, uint8_t m, uint8_t a)
{
    static const uint8_t t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    uint16_t y = 2000U + a;
    if (m < 3U) {
        y--;                                // enero y febrero cuentan como del año anterior
    }
    return (uint8_t) (((y + y / 4U - y / 100U + y / 400U + t[m - 1U] + d) % 7U) + 1U);
}


/* Funciones públicas                                    */

uint8_t rtc_leer(rtc_hora_t *t)
{
    uint8_t b[7];

    i2c_bus_velocidad(I2C_LENTO);                                       // baja el bus para el DS1307
    HAL_StatusTypeDef st = i2c_bus_leer(RTC_DIR, RTC_REG_SEGUNDOS, b, 7);   // lee los 7 registros de una vez
    i2c_bus_velocidad(I2C_RAPIDO);                                      // vuelve a 400 kHz
    if (st != HAL_OK) {
        return 1;
    }
    t->detenido = (b[0] >> 7) & 1U;                     // bit CH
    t->seg      = bcd2bin(b[0] & 0x7F);                 // se ignora el bit CH
    t->min      = bcd2bin(b[1] & 0x7F);
    if (b[2] & 0x40U) {                                // si estaba configurado en 12 horas
        t->hora = (uint8_t)(bcd2bin(b[2] & 0x1FU) % 12U);
        if (b[2] & 0x20U) t->hora += 12U;               // bit PM: convierto a 24 horas
    } else {
        t->hora = bcd2bin(b[2] & 0x3FU);                // formato de 24 horas
    }
    t->dia_sem  = bcd2bin(b[3] & 0x07);
    t->dia      = bcd2bin(b[4] & 0x3F);
    t->mes      = bcd2bin(b[5] & 0x1F);
    t->anio     = bcd2bin(b[6]);
    return 0;
}

uint8_t rtc_set_hora(uint8_t h, uint8_t m, uint8_t s)
{
    uint8_t b[3];

    b[0] = bin2bcd(s) & 0x7F;                           // CH = 0: el reloj arranca
    b[1] = bin2bcd(m);
    b[2] = bin2bcd(h) & 0x3F;                           // bit 6 = 0: formato de 24 h
    i2c_bus_velocidad(I2C_LENTO);
    HAL_StatusTypeDef st = i2c_bus_escribir(RTC_DIR, RTC_REG_SEGUNDOS, b, 3);
    i2c_bus_velocidad(I2C_RAPIDO);
    return (st != HAL_OK);
}

uint8_t rtc_set_fecha(uint8_t d, uint8_t m, uint8_t a)
{
    uint8_t b[4];

    b[0] = bin2bcd(dia_semana(d, m, a));                // el día de la semana se calcula solo
    b[1] = bin2bcd(d);
    b[2] = bin2bcd(m);
    b[3] = bin2bcd(a);
    i2c_bus_velocidad(I2C_LENTO);
    HAL_StatusTypeDef st = i2c_bus_escribir(RTC_DIR, RTC_REG_DIA_SEM, b, 4);
    i2c_bus_velocidad(I2C_RAPIDO);
    return (st != HAL_OK);
}
