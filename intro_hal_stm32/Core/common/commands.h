/*  ejecución de los comandos ya interpretados */

/* ---------- Guarda de inclusión ---------- */
#ifndef COMMANDS_H              // si COMMANDS_H aún no está definido, procesa este archivo
#define COMMANDS_H              // lo define, para que no se incluya dos veces

/* ---------- Librerías necesarias ---------- */
#include <stddef.h>             // define size_t, el tipo para tamaños de buffers
#include "cmd_parser.h"         // trae el tipo cmd_t, que describe el comando a ejecutar

/* ---------- Función pública ---------- */
void commands_execute(const cmd_t *cmd, char *reply, size_t reply_size); // ejecuta el comando y escribe la respuesta en reply

#endif                          // fin de la guarda de inclusión