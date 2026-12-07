/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
/* bus I2C1 compartido por el OLED, el ADXL345 y el RTC DS1307 (PB8 = SCL, PB9 = SDA) */


/* ---------- Librerías ---------- */
#include "stm32f4xx_hal.h"                  // HAL: I2C, GPIO
#include "i2c_bus.h"                        // interfaz pública de este módulo
#include "system.h"                         // Error_Handler()

/* ---------- Configuración ---------- */
#define I2C_TIMEOUT_MS   200U               // tiempo máximo de cada transacción (el OLED envía 1 KB)

/* ---------- Variables privadas ---------- */
static I2C_HandleTypeDef hi2c1;             // handle del I2C1


/* Inicialización                                        */

// libera un módulo que dejó SDA en bajo (pasa si hubo un reset a mitad de una transacción):
// da hasta 9 pulsos de reloj por SCL, luego un STOP, y deja los pines listos para el I2C
static void i2c_bus_liberar(void)
{
    GPIO_InitTypeDef gpio = {0};
    uint8_t i;

    __HAL_RCC_GPIOB_CLK_ENABLE();                               // reloj del puerto B
    gpio.Pin   = GPIO_PIN_8 | GPIO_PIN_9;                       // SCL y SDA como GPIO normales
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;                           // open-drain: nunca fuerza un 1
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio);

    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8 | GPIO_PIN_9, GPIO_PIN_SET);    // suelta ambas líneas
    HAL_Delay(1);
    for (i = 0; (i < 9) && (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_9) == GPIO_PIN_RESET); i++) {   // mientras SDA siga en bajo
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8, GPIO_PIN_RESET);   // SCL abajo
        HAL_Delay(1);
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8, GPIO_PIN_SET);     // SCL arriba: el módulo termina de sacar su byte
        HAL_Delay(1);
    }
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_RESET);       // condición de STOP: SDA baja y luego sube con SCL en alto
    HAL_Delay(1);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_SET);
    HAL_Delay(1);

    HAL_GPIO_DeInit(GPIOB, GPIO_PIN_8 | GPIO_PIN_9);            // HAL_I2C_MspInit los vuelve a configurar como I2C
}

void i2c_bus_init(void)
{
    i2c_bus_liberar();                                          // primero se destraba el bus si hace falta

    hi2c1.Instance             = I2C1;                          // periférico
    hi2c1.Init.ClockSpeed      = 400000;                        // 400 kHz (modo rápido)
    hi2c1.Init.DutyCycle       = I2C_DUTYCYCLE_2;               // relación Tlow/Thigh = 2
    hi2c1.Init.OwnAddress1     = 0;                             // es maestro: no necesita dirección propia
    hi2c1.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;       // direcciones de 7 bits
    hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c1.Init.OwnAddress2     = 0;
    hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c1.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;
    if (HAL_I2C_Init(&hi2c1) != HAL_OK) {                       // llama a HAL_I2C_MspInit y configura el periférico
        Error_Handler();
    }
}

// pines del I2C1: la HAL llama a esta función dentro de HAL_I2C_Init
void HAL_I2C_MspInit(I2C_HandleTypeDef *hi2c)
{
    GPIO_InitTypeDef gpio = {0};

    if (hi2c->Instance != I2C1) {
        return;
    }
    __HAL_RCC_GPIOB_CLK_ENABLE();                               // reloj del puerto B
    __HAL_RCC_I2C1_CLK_ENABLE();                                // reloj del I2C1

    gpio.Pin       = GPIO_PIN_8 | GPIO_PIN_9;                   // PB8 = SCL, PB9 = SDA
    gpio.Mode      = GPIO_MODE_AF_OD;                           // función alterna open-drain (obligatorio en I2C)
    gpio.Pull      = GPIO_PULLUP;                               // pull-up interna de apoyo
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF4_I2C1;                             // AF4 = I2C1
    HAL_GPIO_Init(GPIOB, &gpio);
}


/* Velocidad                                             */

// el DS1307 solo admite 100 kHz; el resto del bus puede ir a 400 kHz
void i2c_bus_velocidad(uint32_t hz)
{
    HAL_I2C_DeInit(&hi2c1);                                     // apaga el periférico
    hi2c1.Init.ClockSpeed = hz;                                 // nueva velocidad
    if (HAL_I2C_Init(&hi2c1) != HAL_OK) {                       // lo vuelve a configurar
        Error_Handler();
    }
}


/* Transacciones (bloqueantes)                           */

// recupera el bus tras un error: reinicia el periférico
static void i2c_bus_recuperar(void)
{
    HAL_I2C_DeInit(&hi2c1);                                     // apaga el periférico
    i2c_bus_liberar();                                          // 9 pulsos de reloj + STOP por si un módulo dejó SDA en bajo
    HAL_I2C_Init(&hi2c1);                                       // lo vuelve a configurar
}

// escribe 'reg' y luego n bytes. Para el OLED, 'reg' es el byte de control (0x00 comandos, 0x40 datos)
HAL_StatusTypeDef i2c_bus_escribir(uint8_t dir, uint8_t reg, const uint8_t *dato, uint16_t n)
{
    HAL_StatusTypeDef st = HAL_I2C_Mem_Write(&hi2c1, (uint16_t) (dir << 1), reg,
                                             I2C_MEMADD_SIZE_8BIT, (uint8_t *) dato, n, I2C_TIMEOUT_MS);
    if (st != HAL_OK) {
        i2c_bus_recuperar();                                    // deja el bus listo para el siguiente intento
    }
    return st;
}

// lee n bytes a partir del registro 'reg' (START, escribe reg, RESTART, lee)
HAL_StatusTypeDef i2c_bus_leer(uint8_t dir, uint8_t reg, uint8_t *dato, uint16_t n)
{
    HAL_StatusTypeDef st = HAL_I2C_Mem_Read(&hi2c1, (uint16_t) (dir << 1), reg,
                                            I2C_MEMADD_SIZE_8BIT, dato, n, I2C_TIMEOUT_MS);
    if (st != HAL_OK) {
        i2c_bus_recuperar();
    }
    return st;
}

// pregunta si hay un dispositivo en la dirección (sirve para el comando i2cscan)
HAL_StatusTypeDef i2c_bus_probar(uint8_t dir)
{
    return HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t) (dir << 1), 1, 5);
}
