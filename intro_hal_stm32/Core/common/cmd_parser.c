/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/*  Analizador de comandos, independiente del hardware */

#include <string.h>                  // Permite comparar cadenas de caracteres con strcmp
#include "cmd_parser.h"               // Incluye las definiciones y estructuras del analizador


typedef struct {                      // Define la estructura de cada entrada de la tabla de comandos
    const char *name;                 // Almacena el nombre textual del comando
    cmd_id_t id;                      // Almacena el identificador asociado al comando
} cmd_entry_t;                        // Nombre del tipo de estructura utilizado para la tabla


static const cmd_entry_t cmd_table[] = { // Tabla que relaciona los comandos escritos con sus identificadores
    { "help",  CMD_HELP  },           // Asocia el comando help con CMD_HELP
    { "info",  CMD_INFO  },           // Asocia el comando info con CMD_INFO
    { "blink", CMD_BLINK },           // Asocia el comando blink con CMD_BLINK
    { "echo",  CMD_ECHO  },           // Asocia el comando echo con CMD_ECHO
    { "pwm",   CMD_PWM   },           // Asocia el comando pwm con CMD_PWM

};


#define CMD_TABLE_LEN  (sizeof cmd_table / sizeof cmd_table[0]) // Calcula la cantidad de elementos de la tabla


static bool is_separator(char c);     // Declara la función que identifica los caracteres separadores


/* Analiza una línea de texto, separa sus palabras y reconoce el comando ingresado */
bool cmd_parse(char *line, cmd_t *cmd)
{
    const char *words[CMD_MAX_ARGS + 1U]; // Guarda los punteros a las palabras encontradas en la línea
    uint8_t word_count = 0U;              // Cuenta cuántas palabras se han identificado
    char *cursor = line;                  // Puntero utilizado para recorrer y modificar la línea original

    cmd->too_many_args = false;            // Inicializa la bandera que indica exceso de argumentos


    /* 1. Separación de la línea en palabras */

    while (*cursor != '\0') {             // Recorre la línea hasta encontrar el carácter de fin de cadena

        if (is_separator(*cursor)) {      // Comprueba si el carácter actual es un separador

            *cursor = '\0';               // Reemplaza el separador por fin de cadena para separar las palabras
            cursor++;                     // Avanza el puntero para continuar recorriendo la línea

        } else if (word_count == (CMD_MAX_ARGS + 1U)) { // Comprueba si se superó el máximo de palabras permitido

            cmd->too_many_args = true;     // Marca que la línea contiene demasiados argumentos
            break;                         // Detiene el análisis porque ya se excedió el límite

        } else {                           // Si el carácter no es separador, comienza una nueva palabra

            words[word_count] = cursor;    // Guarda la dirección donde comienza la palabra actual
            word_count++;                 // Incrementa el contador de palabras identificadas

            while ((*cursor != '\0') && !is_separator(*cursor)) { // Avanza hasta encontrar un separador o el final
                cursor++;                 // Recorre los caracteres que forman la palabra actual
            }
        }
    }


    if (word_count == 0U) {               // Comprueba si la línea estaba vacía o solo contenía separadores
        return false;                      // Retorna false porque no se encontró ningún comando
    }


    /* 2. Identificación del comando en la tabla */

    cmd->name = words[0];                  // Guarda el nombre del comando, que corresponde a la primera palabra
    cmd->id = CMD_UNKNOWN;                 // Inicializa el identificador como comando desconocido

    for (size_t i = 0U; i < CMD_TABLE_LEN; i++) { // Recorre todas las entradas de la tabla de comandos

        if (strcmp(words[0], cmd_table[i].name) == 0) { // Compara el comando ingresado con el nombre de la tabla

            cmd->id = cmd_table[i].id;      // Asigna el identificador correspondiente al comando reconocido
            break;                          // Detiene la búsqueda cuando encuentra coincidencia
        }
    }


    /* 3. Almacenamiento de los argumentos restantes */

    cmd->argc = (uint8_t)(word_count - 1U); // Calcula la cantidad de argumentos excluyendo el comando principal

    for (uint8_t i = 0U; i < cmd->argc; i++) { // Recorre todos los argumentos identificados

        cmd->argv[i] = words[i + 1U];       // Guarda el puntero al argumento en la estructura del comando
    }

    return true;                             // Indica que la línea pudo analizarse correctamente
}


/* Identifica los caracteres que se utilizan para separar las palabras de una línea */
static bool is_separator(char c)
{
    return (c == ' ') || (c == '\t') || (c == '\r') || (c == '\n'); // Reconoce espacio, tabulación y saltos de línea
}