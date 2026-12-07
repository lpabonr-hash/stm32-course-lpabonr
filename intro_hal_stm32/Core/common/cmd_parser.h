/*  interfaz del intérprete de comandos    */

/* ---------- Guarda de inclusión ---------- */
#ifndef CMD_PARSER_H            // si CMD_PARSER_H aún no está definido, procesa este archivo
#define CMD_PARSER_H            // lo define, para que no se incluya dos veces (evita redefiniciones)

/* ---------- Librerías necesarias ---------- */
#include <stdint.h>             // tipos de ancho fijo: uint8_t, etc.
#include <stdbool.h>            // tipo bool y valores true / false

/* ---------- Constantes ---------- */
#define CMD_MAX_ARGS 4U         // máximo de argumentos que guarda un comando (la U = sin signo)

/* ---------- Lista de comandos conocidos ---------- */
typedef enum {
    CMD_HELP,                   // comando "help": muestra la lista de comandos
    CMD_INFO,                   // comando "info": muestra información de la placa
    CMD_BLINK,                  // comando "blink": controla el parpadeo
    CMD_ECHO,                   // comando "echo": devuelve el texto recibido
    CMD_PWM,                    // comando "pwm": controla la salida PWM (se agrega en la Etapa 5)
    CMD_UNKNOWN                 // la palabra no coincide con ningún comando conocido
} cmd_id_t;                     // nombre del tipo: cmd_id_t

/* ---------- Estructura que describe un comando ya interpretado ---------- */
typedef struct {
    cmd_id_t id;                // qué comando es (uno de los valores del enum de arriba)
    const char *name;           // la palabra tal como se escribió, por ejemplo "blink"
    uint8_t argc;               // cuántos argumentos llegaron después del nombre
    const char *argv[CMD_MAX_ARGS]; // los argumentos, uno por posición (solo hasta CMD_MAX_ARGS)
    bool  too_many_args;        // true si llegaron más argumentos de los que caben
} cmd_t;                        // nombre del tipo: cmd_t

/* ---------- Función pública ---------- */
bool cmd_parse(char *line, cmd_t *cmd); // recibe una línea de texto y llena la estructura cmd

#endif                          // fin de la guarda de inclusión