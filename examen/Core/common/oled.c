/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — EXAMEN — 05/12/2026 */
/* pantalla OLED SSD1306 de 128x64 por I2C: framebuffer en RAM + fuente 5x7 (solo mayúsculas) */


/* ---------- Librerías ---------- */
#include "oled.h"                           // interfaz pública de este módulo
#include "i2c_bus.h"                        // escritura por I2C
#include <string.h>                         // memset, strchr
#include <ctype.h>                          // toupper

/* ---------- Variables privadas ---------- */
static uint8_t oled_buf[1024];              // framebuffer: 8 páginas x 128 columnas (1 bit por píxel)

/* ---------- Fuente 5x7: cada carácter son 5 columnas de 8 bits ---------- */
static const uint8_t fuente_num[10][5] = {
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, {0x42,0x61,0x51,0x49,0x46},
    {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
    {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, {0x36,0x49,0x49,0x49,0x36},
    {0x06,0x49,0x49,0x29,0x1E}
};
static const uint8_t fuente_let[26][5] = {
    {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
    {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
    {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}
};
static const char    simbolos[] = " :/-.=";     // mismo orden que fuente_sim
static const uint8_t fuente_sim[6][5] = {
    {0x00,0x00,0x00,0x00,0x00},             // ' '
    {0x00,0x36,0x36,0x00,0x00},             // ':'
    {0x20,0x10,0x08,0x04,0x02},             // '/'
    {0x08,0x08,0x08,0x08,0x08},             // '-'
    {0x00,0x60,0x60,0x00,0x00},             // '.'
    {0x14,0x14,0x14,0x14,0x14}              // '='
};

/* ---------- Secuencia de inicialización del SSD1306 ---------- */
static const uint8_t oled_init_seq[] = {
    0xAE,               // display apagado mientras se configura
    0xD5, 0x80,         // reloj del display
    0xA8, 0x3F,         // multiplexado: 64 filas
    0xD3, 0x00,         // sin desplazamiento vertical
    0x40,               // línea de inicio 0
    0x8D, 0x14,         // habilita la bomba de carga interna
    0x20, 0x00,         // direccionamiento HORIZONTAL (permite enviar el buffer completo)
    0xA1,               // columnas remapeadas
    0xC8,               // filas remapeadas
    0xDA, 0x12,         // configuración de pines COM
    0x81, 0xCF,         // contraste
    0xD9, 0xF1,         // precarga
    0xDB, 0x40,         // nivel VCOMH
    0xA4,               // muestra el contenido de la RAM
    0xA6,               // modo normal (no invertido)
    0xAF                // display encendido
};


/* Funciones privadas                                    */

// busca el dibujo (5 columnas) de un carácter; lo que no existe se dibuja como espacio
static const uint8_t *glifo(char c)
{
    c = (char) toupper((unsigned char) c);              // la fuente solo tiene mayúsculas
    if (c >= '0' && c <= '9') return fuente_num[c - '0'];
    if (c >= 'A' && c <= 'Z') return fuente_let[c - 'A'];
    if (c != '\0') {
        const char *p = strchr(simbolos, c);            // ¿es uno de los símbolos?
        if (p != NULL) return fuente_sim[p - simbolos];
    }
    return fuente_sim[0];
}


/* Funciones públicas                                    */

uint8_t oled_init(void)
{
    // byte de control 0x00: todos los bytes siguientes son comandos
    if (i2c_bus_escribir(OLED_DIR, 0x00, oled_init_seq, sizeof(oled_init_seq)) != HAL_OK) {
        return 1;
    }
    oled_borrar();
    return oled_actualizar();                           // verifico tambien el envio del framebuffer
}

void oled_borrar(void)
{
    memset(oled_buf, 0, sizeof(oled_buf));              // todo apagado
}

// escribe texto en el framebuffer (todavía no se ve hasta llamar a oled_actualizar)
void oled_texto(uint8_t fila, uint8_t col, const char *texto)
{
    uint16_t x = (uint16_t) (col * 6U);                 // cada carácter ocupa 6 píxeles (5 + 1 de espacio)

    if (fila >= 8U) return;                             // protege el framebuffer fuera de las 8 paginas
    while (*texto && x < 123U) {
        const uint8_t *g = glifo(*texto++);
        for (uint8_t k = 0; k < 5; k++) {
            oled_buf[(fila * 128U) + x + k] = g[k];     // una columna de 8 píxeles por byte
        }
        x += 6U;
    }
}

// envía el framebuffer completo (1024 bytes) al display
uint8_t oled_actualizar(void)
{
    const uint8_t rango[] = {0x21, 0, 127, 0x22, 0, 7}; // columnas 0..127 y páginas 0..7
    if (i2c_bus_escribir(OLED_DIR, 0x00, rango, sizeof(rango)) != HAL_OK) return 1U;
    return (i2c_bus_escribir(OLED_DIR, 0x40, oled_buf, sizeof(oled_buf)) != HAL_OK); // datos de pantalla
}
