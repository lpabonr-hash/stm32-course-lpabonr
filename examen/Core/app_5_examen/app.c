/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
/* aplicación del examen: FSM + comandos UART + pantalla OLED                            */
/*                                                                                        */
/*  Estados de la FSM:                                                                    */
/*    REPOSO   : espera un comando o que se cumpla el tiempo de refresco de la pantalla   */
/*    COMANDO  : interpreta la línea recibida por UART                                    */
/*    CAPTURA  : guarda 512 muestras del ADXL345, una por cada INT1                       */
/*    VOLCADO  : envía por UART las muestras guardadas (una línea por pasada)             */
/*    PANTALLA : lee RTC y ADXL345 y refresca el OLED                                     */
/*  Las interrupciones solo levantan banderas; el trabajo lo hace esta FSM.               */


/* ---------- Librerías ---------- */
#include "stm32f4xx_hal.h"                  // HAL: HAL_GetTick, HAL_Delay
#include "app.h"                            // interfaz pública de este módulo
#include "uart_dma.h"                       // UART con DMA
#include "i2c_bus.h"                        // bus I2C1
#include "adxl345.h"                        // acelerómetro (entrada)
#include "rtc_ds1307.h"                     // reloj de tiempo real
#include "oled.h"                           // pantalla
#include "servo.h"                          // servomotor con PWM por TIM4_CH1
#include "mco.h"                            // salida MCO1
#include <stdio.h>                          // snprintf
#include <string.h>                         // strtok, strcmp
#include <stdlib.h>                         // strtol
#include <ctype.h>                          // tolower

/* ---------- Configuración ---------- */
#define N_MUESTRAS     512U                 // datos por arreglo (uno por eje)
#define REFRESCO_MS    500U                 // cada cuánto se actualiza el OLED
#define ALFA_OLED      0.5f                 // peso de la lectura nueva en el filtro EMA
#define TIMEOUT_CAP_MS 3000U                // si INT1 no llega en este tiempo, se aborta la captura

/* ---------- Estados de la FSM ---------- */
typedef enum {
    EST_REPOSO = 0,
    EST_COMANDO,
    EST_CAPTURA,
    EST_VOLCADO,
    EST_PANTALLA
} estado_t;

/* ---------- Variables privadas ---------- */
static estado_t estado = EST_REPOSO;        // estado actual de la FSM
static char     linea[UART_LINEA_TAM];      // comando recibido
static char     msg[96];                    // buffer auxiliar para armar respuestas

static int16_t  acc_x[N_MUESTRAS];          // 512 datos por eje; int16_t porque el ADXL345 entrega
static int16_t  acc_y[N_MUESTRAS];          // 16 bits en complemento a 2 (valores negativos posibles)
static int16_t  acc_z[N_MUESTRAS];
static uint16_t n_cap = 0;                  // muestras capturadas
static uint16_t i_volcado = 0;              // índice del volcado
static uint32_t t_captura = 0;              // marca de tiempo del inicio de la captura
static uint32_t t_primera = 0;               // instante en que guardo la primera muestra
static uint8_t  servo_ok = 0;               // 1 si TIM4 arranco correctamente
static uint32_t t_pantalla = 0;             // marca de tiempo del último refresco del OLED
static uint8_t  adxl_ok = 0;                // 1 si el ADXL345 respondió al arrancar
static uint8_t  oled_ok = 0;                // 1 si el OLED respondió al arrancar

/* Filtro exclusivo de la pantalla: no modifica los arreglos de captura. */
static float x_filtrado, y_filtrado, z_filtrado; // resultado previo, en cuentas
static uint8_t filtro_listo = 0U;               // indica si ya tengo una primera lectura valida

/* ---------- Prototipos privados ---------- */
static void procesar_comando(char *texto);
static void pantalla_actualizar(void);
static void filtro_oled_actualizar(int16_t x, int16_t y, int16_t z);
static void cmd_help(void);
static void cmd_mcosrc(char *a1);
static void cmd_mcodiv(char *a1);
static void cmd_settime(char *a1, char *a2, char *a3);
static void cmd_setdate(char *a1, char *a2, char *a3);
static void cmd_gettime(void);
static void cmd_getdate(void);
static void cmd_capture(void);
static void cmd_dump(void);
static void cmd_accel(void);
static void cmd_i2cscan(void);
static void cmd_servoang(char *a1);
static void cmd_servoenable(char *a1);
static void cmd_servoget(void);
static uint8_t leer_entero(const char *texto, int minimo, int maximo, int *valor);
static uint8_t fecha_valida(int d, int m, int a);


/* ============================================================================
 *                         MÁQUINA DE ESTADOS (FSM)
 * ==========================================================================*/

void app_loop(void)
{
    switch (estado) {

    case EST_REPOSO:
        if (uart_hay_comando()) {                           // llegó una línea por UART
            estado = EST_COMANDO;
        } else if ((HAL_GetTick() - t_pantalla) >= REFRESCO_MS) {   // toca refrescar el OLED
            estado = EST_PANTALLA;
        }
        break;

    case EST_COMANDO:
        uart_leer_comando(linea, sizeof(linea));            // copia la línea y rearma la recepción
        estado = EST_REPOSO;                                // por defecto se vuelve a reposo
        procesar_comando(linea);                            // puede cambiar 'estado' (capture, dump)
        break;

    case EST_CAPTURA:
        if ((HAL_GetTick() - t_captura) > TIMEOUT_CAP_MS) { // limite total de la captura
            adxl_int(0);                                   // deshabilito DATA_READY
            uart_print("ERROR: timeout, revise INT1 (PA7)\r\n");
            n_cap = 0;                                     // no permito volcar una captura incompleta
            estado = EST_REPOSO;
        } else if (adxl_hay_dato()) {                      // solo la ISR EXTI avisa que hay dato
            if (adxl_leer(&acc_x[n_cap], &acc_y[n_cap], &acc_z[n_cap])) {
                adxl_int(0);                               // error I2C: aborto la captura
                uart_print("ERROR I2C durante la captura\r\n");
                n_cap = 0;
                estado = EST_REPOSO;
            } else {
                uint32_t ahora = HAL_GetTick();             // instante de la lectura, en ms
                if (n_cap == 0U) t_primera = ahora;         // guardo el instante de la primera muestra
                n_cap++;                                   // una muestra de cada eje guardada
                if (n_cap >= N_MUESTRAS) {
                    uint32_t intervalo = ahora - t_primera; // 511 intervalos entre 512 muestras
                    uint32_t irq = adxl_get_interrupciones(); // flancos EXTI observados hasta el final
                    uint32_t fs = intervalo ? ((N_MUESTRAS - 1U) * 1000U + intervalo/2U) / intervalo : 0U;
                    if (adxl_int(0)) {                     // verifico que DATA_READY se apago
                        uart_print("AVISO: no se pudo apagar INT1\r\n");
                    }
                    snprintf(msg, sizeof(msg), "CAPTURA LISTA (512 muestras en %lu ms)\r\n",
                             (unsigned long)(ahora - t_captura));
                    uart_print(msg);
                    snprintf(msg, sizeof(msg), "ODR=%u Hz | Fs aprox=%lu Hz | EXTI=%lu\r\n",
                             (unsigned)ADXL_ODR_HZ, (unsigned long)fs, (unsigned long)irq);
                    uart_print(msg);                       // diagnostico, fuera de cualquier ISR
                    estado = EST_REPOSO;
                }
            }
        }
        break;

    case EST_VOLCADO:
        if (uart_tx_libre()) {                              // una línea por pasada, sin bloquear
            snprintf(msg, sizeof(msg), "%3u,%d,%d,%d\r\n",
                     i_volcado, acc_x[i_volcado], acc_y[i_volcado], acc_z[i_volcado]);
            uart_print(msg);
            i_volcado++;
            if (i_volcado >= N_MUESTRAS) {
                uart_print("FIN\r\n");
                estado = EST_REPOSO;
            }
        }
        break;

    case EST_PANTALLA:
        pantalla_actualizar();                              // RTC + ADXL345 + OLED
        t_pantalla = HAL_GetTick();
        estado = EST_REPOSO;
        break;

    default:
        estado = EST_REPOSO;
        break;
    }
}


/* ============================================================================
 *                              INICIALIZACIÓN
 * ==========================================================================*/

void app_init(void)
{
    // el LED de estado (heartbeat, PH1 con TIM2) ya lo arrancó main.c antes de llamar a app_init()
    uart_dma_init();                        // USART2 + DMA a 115200
    i2c_bus_init();                         // I2C1 a 400 kHz
    mco_init();                             // arranca el LSE y deja MCO1 activo en PA8
    servo_ok = (servo_init() == 0U);         // PWM autonomo en PB6; inicia en 90 grados
    if (!servo_ok) uart_print("ERROR: PWM del servo\r\n");

    HAL_Delay(300);                         // tiempo de arranque de los módulos I2C (en frío tardan más)

    adxl_ok = (adxl_init() == 0);           // configura el ADXL345 (800 Hz, INT1)
    if (!adxl_ok) {
        uart_print("ERROR: ADXL345 no responde (se reintenta solo)\r\n");
    }
    oled_ok = (oled_init() == 0);           // configura el OLED
    if (!oled_ok) {
        uart_print("ERROR: OLED no responde (se reintenta solo)\r\n");
    }
    uart_print("\r\nEXAMEN TALLER V - escriba help\r\n");

    t_pantalla = HAL_GetTick();
}


/* ============================================================================
 *                                 PANTALLA
 * ==========================================================================*/

// Filtro paso bajo exponencial (EMA), ejecutado fuera de las interrupciones.
// Solo lo actualizo al refrescar el OLED, aproximadamente cada 500 ms.
static void filtro_oled_actualizar(int16_t x, int16_t y, int16_t z)
{
    if (!filtro_listo) {                     // la primera lectura evita arrancar desde cero
        x_filtrado = (float)x;
        y_filtrado = (float)y;
        z_filtrado = (float)z;
        filtro_listo = 1U;
    } else {
        // Y[n] = alfa * X[n] + (1 - alfa) * Y[n-1], independiente para cada eje
        x_filtrado = ALFA_OLED * x + (1.0f - ALFA_OLED) * x_filtrado;
        y_filtrado = ALFA_OLED * y + (1.0f - ALFA_OLED) * y_filtrado;
        z_filtrado = ALFA_OLED * z + (1.0f - ALFA_OLED) * z_filtrado;
    }
}

// muestra RTC, aceleración filtrada, elemento de salida (servo) y estado del MCO1
static void pantalla_actualizar(void)
{
    rtc_hora_t t;
    int16_t x, y, z;
    char fila[24];

    if (!adxl_ok) {                                         // si no arrancó, se reintenta en cada refresco
        adxl_ok = (adxl_init() == 0);
    }
    if (!oled_ok) {
        oled_ok = (oled_init() == 0);
        if (!oled_ok) {
            return;                                         // sin OLED no hay nada que dibujar
        }
    }

    oled_borrar();                                          // limpia el framebuffer

    if (rtc_leer(&t) == 0) {
        snprintf(fila, sizeof(fila), "RTC %02d:%02d:%02d", t.hora, t.min, t.seg);
        oled_texto(0, 0, fila);
        snprintf(fila, sizeof(fila), "FECHA %02d/%02d/20%02d", t.dia, t.mes, t.anio);
        oled_texto(1, 0, fila);
    } else {
        oled_texto(0, 0, "RTC ERROR I2C");
    }

    if (adxl_ok && (adxl_leer(&x, &y, &z) == 0)) {
        filtro_oled_actualizar(x, y, z);                  // suavizo solo lo que se ve en la pantalla
        // Cada cuenta vale 3.9 mg; convierto a entero para mostrar sin printf de float.
        snprintf(fila, sizeof(fila), "FILT X=%d MG", (int)(x_filtrado * 3.9f));
        oled_texto(2, 0, fila);
        snprintf(fila, sizeof(fila), "FILT Y=%d MG", (int)(y_filtrado * 3.9f));
        oled_texto(3, 0, fila);
        snprintf(fila, sizeof(fila), "FILT Z=%d MG", (int)(z_filtrado * 3.9f));
        oled_texto(4, 0, fila);
    } else {
        filtro_listo = 0U;                                // reinicio el filtro al recuperar el sensor
        oled_texto(2, 0, "ACC ERROR");
    }

    if (!servo_ok) {
        oled_texto(5, 0, "SERVO ERROR");                    // fallo la inicializacion de TIM4
    } else {
        snprintf(fila, sizeof(fila), "SERVO %u %s", (unsigned)servo_get_angulo(),
                 servo_get_activo() ? "GRADOS" : "OFF");   // posicion ordenada, no medida
        oled_texto(5, 0, fila);
    }

    snprintf(fila, sizeof(fila), "MCO1 %s /%d", mco_nombre_fuente(), mco_get_div());
    oled_texto(6, 0, fila);

    oled_ok = (oled_actualizar() == 0U);                    // si falla, reintento en el proximo refresco
}


/* ============================================================================
 *                              COMANDOS UART
 * ==========================================================================*/

// separa la línea en palabras y llama al comando que corresponda
static void procesar_comando(char *texto)
{
    char *cmd = strtok(texto, " \r\n");                     // primera palabra = comando
    char *a1, *a2, *a3;

    if (cmd == NULL) {                                      // línea vacía
        return;
    }
    for (char *p = cmd; *p; p++) {                          // el comando no distingue mayúsculas
        *p = (char) tolower((unsigned char) *p);
    }
    a1 = strtok(NULL, " :/\r\n");                           // argumentos: separados por espacio, ':' o '/'
    a2 = strtok(NULL, " :/\r\n");
    a3 = strtok(NULL, " :/\r\n");

    if      (strcmp(cmd, "help")    == 0) cmd_help();
    else if (strcmp(cmd, "mcosrc")  == 0) cmd_mcosrc(a1);
    else if (strcmp(cmd, "mcodiv")  == 0) cmd_mcodiv(a1);
    else if (strcmp(cmd, "settime") == 0) cmd_settime(a1, a2, a3);
    else if (strcmp(cmd, "setdate") == 0) cmd_setdate(a1, a2, a3);
    else if (strcmp(cmd, "gettime") == 0) cmd_gettime();
    else if (strcmp(cmd, "getdate") == 0) cmd_getdate();
    else if (strcmp(cmd, "capture") == 0) cmd_capture();
    else if (strcmp(cmd, "dump")    == 0) cmd_dump();
    else if (strcmp(cmd, "accel")   == 0) cmd_accel();
    else if (strcmp(cmd, "i2cscan") == 0) cmd_i2cscan();
    else if (strcmp(cmd, "servoang") == 0) cmd_servoang(a1);
    else if (strcmp(cmd, "servoenable") == 0) cmd_servoenable(a1);
    else if (strcmp(cmd, "servoget") == 0) cmd_servoget();
    else uart_print("COMANDO NO VALIDO (escriba help)\r\n");
}

static void cmd_help(void)
{
    uart_print("\r\n--- COMANDOS ---\r\n");
    uart_print("help                 esta ayuda\r\n");
    uart_print("mcosrc hsi|lse|pll   fuente de MCO1\r\n");
    uart_print("mcodiv 1..5          preescaler de MCO1\r\n");
    uart_print("settime hh mm ss     ajusta la hora del RTC\r\n");
    uart_print("setdate dd mm aa     ajusta la fecha del RTC\r\n");
    uart_print("gettime / getdate    lee hora / fecha del RTC\r\n");
    uart_print("capture              captura 512 muestras del ADXL345\r\n");
    uart_print("dump                 imprime n,x,y,z de la captura\r\n");
    uart_print("accel                una lectura instantanea\r\n");
    uart_print("i2cscan              lista los dispositivos del bus I2C\r\n");
    uart_print("servoang 0..180      ordena la posicion del servo\r\n");
    uart_print("servoenable 0|1     apaga o activa los pulsos PWM\r\n");
    uart_print("servoget             consulta angulo y pulso ordenados\r\n");
}

static void cmd_mcosrc(char *a1)
{
    uint8_t fuente = 0xFF;

    if (a1 != NULL) {
        for (char *p = a1; *p; p++) {
            *p = (char) tolower((unsigned char) *p);
        }
        if      (strcmp(a1, "hsi") == 0) fuente = MCO_HSI;
        else if (strcmp(a1, "lse") == 0) fuente = MCO_LSE;
        else if (strcmp(a1, "pll") == 0) fuente = MCO_PLL;
    }
    if (fuente == 0xFF) {
        uart_print("USO: mcosrc hsi|lse|pll\r\n");
        return;
    }
    if (mco_set_fuente(fuente)) {                           // el LSE solo se acepta si arrancó
        uart_print("ERROR: LSE no esta listo (cristal 32.768 kHz)\r\n");
        return;
    }
    snprintf(msg, sizeof(msg), "MCO1 = %s /%d\r\n", mco_nombre_fuente(), mco_get_div());
    uart_print(msg);
}

static void cmd_mcodiv(char *a1)
{
    int d;

    if (!leer_entero(a1, 1, 5, &d)) {
        uart_print("USO: mcodiv 1..5\r\n");
        return;
    }
    mco_set_div((uint8_t) d);
    snprintf(msg, sizeof(msg), "MCO1 = %s /%d\r\n", mco_nombre_fuente(), mco_get_div());
    uart_print(msg);
}

static void cmd_settime(char *a1, char *a2, char *a3)
{
    int h, m, s;

    if (!a1 || !a2 || !a3) {
        uart_print("USO: settime hh mm ss\r\n");
        return;
    }
    if (!leer_entero(a1, 0, 23, &h) || !leer_entero(a2, 0, 59, &m) || !leer_entero(a3, 0, 59, &s)) {
        uart_print("ERROR: valores fuera de rango\r\n");
        return;
    }
    if (rtc_set_hora((uint8_t) h, (uint8_t) m, (uint8_t) s)) {
        uart_print("ERROR I2C con el RTC\r\n");
    } else {
        uart_print("HORA AJUSTADA\r\n");
    }
}

static void cmd_setdate(char *a1, char *a2, char *a3)
{
    int d, m, a;

    if (!a1 || !a2 || !a3) {
        uart_print("USO: setdate dd mm aa\r\n");
        return;
    }
    if (!leer_entero(a1, 1, 31, &d) || !leer_entero(a2, 1, 12, &m) || !leer_entero(a3, 0, 2099, &a)) {
        uart_print("ERROR: valores fuera de rango\r\n");
        return;
    }
    if (a >= 2000) a -= 2000;                               // acepta 26 o 2026
    if (!fecha_valida(d, m, a)) {                          // rechaza 31 de febrero, por ejemplo
        uart_print("ERROR: valores fuera de rango\r\n");
        return;
    }
    if (rtc_set_fecha((uint8_t) d, (uint8_t) m, (uint8_t) a)) {
        uart_print("ERROR I2C con el RTC\r\n");
    } else {
        uart_print("FECHA AJUSTADA\r\n");
    }
}

static void cmd_gettime(void)
{
    rtc_hora_t t;

    if (rtc_leer(&t)) {
        uart_print("ERROR I2C con el RTC\r\n");
        return;
    }
    snprintf(msg, sizeof(msg), "HORA %02d:%02d:%02d%s\r\n", t.hora, t.min, t.seg,
             t.detenido ? "  (RTC DETENIDO: use settime)" : "");
    uart_print(msg);
}

static void cmd_getdate(void)
{
    static const char *dias[8] = {"?", "DOM", "LUN", "MAR", "MIE", "JUE", "VIE", "SAB"};
    rtc_hora_t t;

    if (rtc_leer(&t)) {
        uart_print("ERROR I2C con el RTC\r\n");
        return;
    }
    snprintf(msg, sizeof(msg), "FECHA %s %02d/%02d/20%02d\r\n", dias[t.dia_sem & 7], t.dia, t.mes, t.anio);
    uart_print(msg);
}

// inicia la captura: INT1 -> EXTI7 -> bandera -> la FSM guarda cada muestra
static void cmd_capture(void)
{
    int16_t x, y, z;

    if (!adxl_ok) {
        uart_print("ERROR: ADXL345 no inicializado\r\n");
        return;
    }
    n_cap = 0;
    uart_print("CAPTURANDO...\r\n");                      // anuncio antes de iniciar para no demorar la primera muestra
    if (adxl_int(0) || adxl_leer(&x, &y, &z)) {             // limpio el dato anterior antes de habilitar INT1
        uart_print("ERROR I2C al preparar captura\r\n");
        return;
    }
    t_captura = HAL_GetTick();
    if (adxl_int(1)) {                                      // habilito DATA_READY y limpio la bandera antigua
        uart_print("ERROR I2C al habilitar INT1\r\n");
        return;
    }
    estado = EST_CAPTURA;
}

static void cmd_dump(void)
{
    if (n_cap < N_MUESTRAS) {
        uart_print("NO HAY DATOS: use capture primero\r\n");
        return;
    }
    uart_print("n,x,y,z\r\n");
    i_volcado = 0;
    estado = EST_VOLCADO;
}

static void cmd_accel(void)
{
    int16_t x, y, z;

    if (adxl_leer(&x, &y, &z)) {
        uart_print("ERROR I2C con el ADXL345\r\n");
        return;
    }
    snprintf(msg, sizeof(msg), "X=%d Y=%d Z=%d cuentas | X=%d Y=%d Z=%d mg\r\n",
             x, y, z, x * 39 / 10, y * 39 / 10, z * 39 / 10);
    uart_print(msg);
}

// recorre todas las direcciones y muestra las que responden (esperado: 0x3C, 0x50, 0x53, 0x68)
static void cmd_i2cscan(void)
{
    uint8_t d, hallados = 0;

    uart_print("Escaneando I2C...\r\n");
    i2c_bus_velocidad(100000U);                            // escaneo a velocidad compatible con DS1307
    for (d = 0x08U; d <= 0x77U; d++) {                     // omito las direcciones reservadas
        if (i2c_bus_probar(d) == HAL_OK) {
            snprintf(msg, sizeof(msg), "  dispositivo en 0x%02X\r\n", d);
            uart_print(msg);
            hallados++;
        }
    }
    i2c_bus_velocidad(400000U);                            // restauro velocidad para OLED y ADXL345
    if (hallados == 0) {
        uart_print("  ninguno: revise cableado y pull-ups\r\n");
    }
}


/* Comandos del servo: se ejecutan en EST_COMANDO, no en interrupciones. */
static void cmd_servoang(char *a1)
{
    int angulo;
    if (!leer_entero(a1, 0, 180, &angulo)) {                // valido antes de convertir a uint16_t
        uart_print("USO: servoang 0..180\r\n");
        return;
    }
    if (!servo_ok || servo_set_angulo((uint16_t)angulo)) {
        uart_print("ERROR: servo no inicializado\r\n");
        return;
    }
    cmd_servoget();                                       // muestro la orden que acabo de guardar
}

static void cmd_servoenable(char *a1)
{
    int activo;
    if (!leer_entero(a1, 0, 1, &activo)) {
        uart_print("USO: servoenable 0|1\r\n");
        return;
    }
    if (!servo_ok || servo_set_activo((uint8_t)activo)) {
        uart_print("ERROR: servo no inicializado\r\n");
        return;
    }
    cmd_servoget();                                       // CCR1 = 0 sin pulsos; 1 recupera el angulo
}

static void cmd_servoget(void)
{
    if (!servo_ok) {
        uart_print("ERROR: servo no inicializado\r\n");
        return;
    }
    snprintf(msg, sizeof(msg), "SERVO = %u grados | PWM %s | pulso %u us\r\n",
             (unsigned)servo_get_angulo(), servo_get_activo() ? "ON" : "OFF",
             (unsigned)servo_get_pulso());                  // no tengo sensor de posicion real
    uart_print(msg);
}

/* Validaciones de argumentos: no uso atoi porque una palabra se convierte en cero. */
static uint8_t leer_entero(const char *texto, int minimo, int maximo, int *valor)
{
    char *fin;
    long n;
    if (texto == NULL || *texto == '\0') return 0U;
    n = strtol(texto, &fin, 10);                            // convierto en base 10 y reviso el final
    if (fin == texto || *fin != '\0' || n < minimo || n > maximo) return 0U;
    *valor = (int)n;
    return 1U;
}

static uint8_t fecha_valida(int d, int m, int a)
{
    static const uint8_t dias[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (a < 0 || a > 99 || m < 1 || m > 12 || d < 1) return 0U;
    int maximo = dias[m - 1];                              // dias del mes normal
    if (m == 2 && (a % 4) == 0) maximo = 29;                // bisiestos entre 2000 y 2099
    return (d <= maximo);
}
