/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
/* acelerómetro ADXL345 por I2C; INT1 (PA7) avisa "dato listo" por la interrupción externa EXTI7 */


/* ---------- Librerías ---------- */
#include "stm32f4xx_hal.h"                  // HAL: GPIO, EXTI
#include "adxl345.h"                        // interfaz pública de este módulo
#include "i2c_bus.h"                        // lectura y escritura por I2C

/* ---------- Registros del ADXL345 ---------- */
#define ADXL_REG_DEVID       0x00           // identificador de fábrica (debe valer 0xE5)
#define ADXL_REG_BW_RATE     0x2C           // velocidad de salida de datos (ODR)
#define ADXL_REG_POWER_CTL   0x2D           // bit Measure: enciende la medición
#define ADXL_REG_INT_ENABLE  0x2E           // qué eventos generan interrupción
#define ADXL_REG_INT_MAP     0x2F           // por cuál pin sale cada interrupción (0 = INT1)
#define ADXL_REG_DATA_FORMAT 0x31           // rango y resolución
#define ADXL_REG_DATAX0      0x32           // primer byte de X (siguen X1, Y0, Y1, Z0, Z1)

/* ---------- Configuración ---------- */
#define ADXL_INT_PORT        GPIOA          // INT1 del ADXL345 llega a PA7
#define ADXL_INT_PIN         GPIO_PIN_7

/* ---------- Variables privadas ---------- */
static volatile uint32_t adxl_irq_count = 0; // numero de avisos de EXTI desde la ultima captura
static volatile uint8_t adxl_flag = 0;      // la ISR la pone en 1 cuando hay dato nuevo


/* Interrupción externa                                  */

static void adxl_exti_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();                       // reloj del puerto A
    gpio.Pin  = ADXL_INT_PIN;                           // PA7
    gpio.Mode = GPIO_MODE_IT_RISING;                    // interrupción por flanco de subida (INT1 activa en alto)
    gpio.Pull = GPIO_PULLDOWN;                          // pull-down para que no flote si se desconecta
    HAL_GPIO_Init(ADXL_INT_PORT, &gpio);

    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 2, 0);           // PA7 usa la línea EXTI7 (grupo 9_5)
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
}

void EXTI9_5_IRQHandler(void)                           // el hardware entra aquí cuando INT1 sube
{
    HAL_GPIO_EXTI_IRQHandler(ADXL_INT_PIN);             // la HAL limpia el flag y llama al callback
}

void HAL_GPIO_EXTI_Callback(uint16_t pin)               // ISR corta: solo levanta la bandera
{
    if (pin == ADXL_INT_PIN) {
        adxl_flag = 1;
        adxl_irq_count++;                             // solo cuento el evento; no leo el I2C aqui
    }
}


/* Funciones públicas                                    */

// configura el ADXL345: 800 Hz, ±2 g en resolución completa, DATA_READY por INT1
uint8_t adxl_init(void)
{
    uint8_t id = 0, v, err = 0;

    adxl_exti_init();                                                   // primero la interrupción externa
    if (i2c_bus_leer(ADXL_DIR, ADXL_REG_DEVID, &id, 1) != HAL_OK) {     // ¿responde?
        return 1;
    }
    if (id != 0xE5) {                                                   // el ID de fábrica es 0xE5
        return 1;
    }
    v = 0x0D;  err |= (i2c_bus_escribir(ADXL_DIR, ADXL_REG_BW_RATE, &v, 1) != HAL_OK);      // ODR = 800 Hz
    v = 0x08;  err |= (i2c_bus_escribir(ADXL_DIR, ADXL_REG_DATA_FORMAT, &v, 1) != HAL_OK);  // FULL_RES, ±2 g, INT activa en alto
    v = 0x00;  err |= (i2c_bus_escribir(ADXL_DIR, ADXL_REG_INT_MAP, &v, 1) != HAL_OK);      // todas las INT por INT1
    v = 0x00;  err |= (i2c_bus_escribir(ADXL_DIR, ADXL_REG_INT_ENABLE, &v, 1) != HAL_OK);   // INT apagada hasta capturar
    v = 0x08;  err |= (i2c_bus_escribir(ADXL_DIR, ADXL_REG_POWER_CTL, &v, 1) != HAL_OK);    // bit Measure = 1
    return err;
}

// lee los 6 bytes de X, Y, Z (little-endian, complemento a 2)
uint8_t adxl_leer(int16_t *x, int16_t *y, int16_t *z)
{
    uint8_t b[6];

    if (i2c_bus_leer(ADXL_DIR, ADXL_REG_DATAX0, b, 6) != HAL_OK) {
        return 1;
    }
    *x = (int16_t) ((b[1] << 8) | b[0]);                // X = byte alto y byte bajo
    *y = (int16_t) ((b[3] << 8) | b[2]);
    *z = (int16_t) ((b[5] << 8) | b[4]);
    return 0;
}

// habilita o apaga DATA_READY; devuelve error si no se pudo escribir el registro
uint8_t adxl_int(uint8_t activar)
{
    uint8_t v = activar ? 0x80 : 0x00;
    if (activar) {
        uint32_t primask = __get_PRIMASK();             // guardo el estado previo de las interrupciones
        __disable_irq();                               // seccion critica corta, sin I2C ni esperas
        adxl_flag = 0;                                 // no uso un aviso viejo para una captura nueva
        adxl_irq_count = 0;
        __HAL_GPIO_EXTI_CLEAR_IT(ADXL_INT_PIN);         // limpio cualquier aviso EXTI pendiente
        __set_PRIMASK(primask);                         // restauro las interrupciones como estaban
    }
    return (i2c_bus_escribir(ADXL_DIR, ADXL_REG_INT_ENABLE, &v, 1) != HAL_OK);
}

// solo la ISR de EXTI autoriza una lectura durante la captura (sin consultar PA7 por polling)
uint8_t adxl_hay_dato(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();                                   // leo y limpio la bandera de forma atomica
    uint8_t dato = adxl_flag;
    adxl_flag = 0;
    __set_PRIMASK(primask);                             // no dejo interrupciones deshabilitadas al leer I2C
    return dato;
}

uint32_t adxl_get_interrupciones(void)
{
    return adxl_irq_count;                             // lectura alineada de 32 bits en Cortex-M4
}
