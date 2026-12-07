/* Autor: LUIS CAMILO PABON RODRIGUEZ — TALLER V — 27/11/2026 */
/* Core/common/commands.c  what each command does; no UART code in this file */ // Define la lógica de cada comando sin depender del transporte UART
#include <stdio.h> // Incluye funciones estándar de formato como snprintf
#include <stdlib.h> // Incluye utilidades estándar como strtol
#include "stm32f4xx_hal.h" // Incluye tipos y funciones HAL como HAL_GetTick
#include "commands.h" // Incluye la interfaz pública del módulo de comandos
#include "heartbeat.h" // Incluye funciones y rangos del parpadeo (heartbeat)
#include "pwm.h" // Incluye pwm_set_duty() para modificar el ciclo útil del PWM

static void cmd_blink(const cmd_t *cmd, char *reply, size_t size); // Declara el manejador interno del comando blink
static void cmd_echo(const cmd_t *cmd, char *reply, size_t size); // Declara el manejador interno del comando echo
static void cmd_pwm(const cmd_t *cmd, char *reply, size_t size); // Declara el manejador interno del comando pwm

/* Runs one parsed command and writes its answer into reply (one line).
   The enum + switch makes every call direct: no function pointers. */ // Ejecuta un comando ya parseado y escribe su respuesta en reply
void commands_execute(const cmd_t *cmd, char *reply, size_t size) // Despacha la ejecución según el identificador del comando
{
    if (cmd->too_many_args) { // Comprueba si se superó el máximo de argumentos permitidos
        (void)snprintf(reply, size, "error: too many arguments"); // Escribe el mensaje de error por exceso de argumentos
        return; // Sale sin ejecutar ningún comando
    }

    switch (cmd->id) { // Selecciona la acción según cmd->id
    case CMD_HELP: // Caso para el comando help
        (void)snprintf(reply, size, // Escribe la lista de comandos disponibles incluyendo pwm <0..100>
                       "commands: help, info, blink <ms>, echo <text>, pwm <0..100>"); // Cadena de ayuda devuelta por UART
        break; // Termina el caso CMD_HELP
    case CMD_INFO: // Caso para el comando info
        (void)snprintf(reply, size, "uptime %lu ms, blink %lu ms", // Formatea el tiempo activo y el período del parpadeo
                       (unsigned long)HAL_GetTick(), // Lee los milisegundos transcurridos desde el inicio
                       (unsigned long)heartbeat_get_period()); // Lee el período actual de blink en milisegundos
        break; // Termina el caso CMD_INFO
    case CMD_BLINK: // Caso para el comando blink
        cmd_blink(cmd, reply, size); // Valida y aplica el nuevo período de parpadeo
        break; // Termina el caso CMD_BLINK
    case CMD_ECHO: // Caso para el comando echo
        cmd_echo(cmd, reply, size); // Reconstruye y devuelve el texto de argumentos
        break; // Termina el caso CMD_ECHO
    case CMD_PWM: // Caso para el comando pwm
        cmd_pwm(cmd, reply, size); // Valida y aplica el porcentaje de ciclo útil al PWM
        break; // Termina el caso CMD_PWM
    case CMD_UNKNOWN: // Caso explícito para comandos no reconocidos
    default: // Cualquier otro valor no previsto cae aquí
        (void)snprintf(reply, size, // Formatea el error de comando desconocido
                       "error: unknown command '%s' (type help)", cmd->name); // Inserta el nombre del comando ingresado
        break; // Termina el caso por defecto
    }
}

/* "blink <ms>": checks that the argument is a whole number in the allowed
   range, then changes the heartbeat's period. */ // Valida el argumento y actualiza el período de blink
static void cmd_blink(const cmd_t *cmd, char *reply, size_t size) // Implementación del comando blink
{
    char *end = NULL; // Apuntará al primer carácter no válido tras strtol
    long period_ms; // Guarda el valor numérico leído del argumento

    if (cmd->argc != 1U) { // Verifica que haya exactamente un argumento
        (void)snprintf(reply, size, "usage: blink <ms>"); // Muestra el formato esperado para blink
        return; // Sale sin cambiar el período
    }

    period_ms = strtol(cmd->argv[0], &end, 10); // Convierte el argumento a entero decimal
    if ((end == cmd->argv[0]) || (*end != '\0')) { // Comprueba que no esté vacío y que todo el texto sea numérico
        (void)snprintf(reply, size, "error: '%s' is not a number", cmd->argv[0]); // Informa que el argumento no es un número válido
    } else if ((period_ms < 0L) || !heartbeat_set_period((uint32_t)period_ms)) { // Rechaza valores negativos o fuera de rango
        (void)snprintf(reply, size, "error: blink accepts %u to %u ms", // Indica los límites permitidos para blink
                       HEARTBEAT_MIN_MS, HEARTBEAT_MAX_MS); // Inserta los valores mínimo y máximo de heartbeat.h
    } else { // El período fue aceptado y aplicado
        (void)snprintf(reply, size, "ok: blink %ld ms", period_ms); // Confirma el nuevo período en la respuesta
    }
}

/* "echo <text>": copies the arguments back, separated by one space.
   Stops early if reply is full; the text always ends in '\0'. */ // Concatena los argumentos separados por un espacio sin desbordar reply
static void cmd_echo(const cmd_t *cmd, char *reply, size_t size) // Implementación del comando echo
{
    size_t used = 0U; // Acumula la cantidad de caracteres escritos en reply

    reply[0] = '\0'; // Deja reply vacío si el comando no lleva argumentos

    for (uint8_t i = 0U; i < cmd->argc; i++) { // Recorre cada argumento recibido
        /* at the first free place: a space (except before word 1), then the word */ // Inserta espacio previo desde el segundo argumento
        int written = snprintf(&reply[used], size - used, "%s%s", // Escribe el separador y la palabra en la posición disponible
                               (i == 0U) ? "" : " ", cmd->argv[i]); // Sin espacio inicial; un espacio antes de cada palabra extra
        /* snprintf returns how many characters it handled, without the '\0'.
           Negative = error; equal or larger than the room left = cut: stop here */ // Comprueba si hubo error o falta de espacio en reply
        if ((written < 0) || ((size_t)written >= (size - used))) { // Detiene si el texto no cabe completo
            break; // Evita desbordar o cortar una palabra a medias
        }
        used += (size_t)written; // Avanza el contador de bytes usados en reply
    }
}

/* "pwm <percent>": checks that the argument is a whole number from 0 to 100,
   then changes the duty cycle of the PWM output. */ // Valida el rango 0..100 y ajusta el ciclo útil del PWM
static void cmd_pwm(const cmd_t *cmd, char *reply, size_t size) // Implementación final del comando pwm en el punto 5.C
{
    char *end = NULL; // Apuntará al primer carácter no numérico tras strtol
    long percent; // Almacena el porcentaje leído desde el argumento

    if (cmd->argc != 1U) { // Verifica que se haya enviado exactamente un argumento
        (void)snprintf(reply, size, "usage: pwm <0..100>"); // Muestra la sintaxis correcta del comando
        return; // Sale sin modificar el PWM
    }

    percent = strtol(cmd->argv[0], &end, 10); // Convierte el argumento a entero en base 10
    if ((end == cmd->argv[0]) || (*end != '\0')) { // Comprueba que no esté vacío y que no haya caracteres extra inválidos
        (void)snprintf(reply, size, "error: '%s' is not a number", cmd->argv[0]); // Reporta que el argumento no es un número
    } else if ((percent < 0L) || (percent > 100L)) { // Verifica que el porcentaje esté entre 0 y 100
        (void)snprintf(reply, size, "error: pwm accepts 0 to 100 %%"); // Informa el rango válido del ciclo útil
    } else if (!pwm_set_duty((uint32_t)percent)) { // Aplica el ciclo útil y comprueba si pwm_init() fue ejecutado
        (void)snprintf(reply, size, "error: pwm is not started in this application"); // Avisa si el PWM no está iniciado
    } else { // El ciclo útil se actualizó correctamente
        (void)snprintf(reply, size, "ok: pwm %ld %%", percent); // Confirma el porcentaje aplicado en la respuesta
    }
}