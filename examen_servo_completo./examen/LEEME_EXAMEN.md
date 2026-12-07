# Taller V — actualización del proyecto

## Cómo usar esta versión

1. Conserva una copia del proyecto que ya funciona.
2. Si vas a usar el proyecto completo, extrae el ZIP y abre la carpeta `examen` en VS Code. Si vas a actualizar tu copia actual, usa el ZIP de archivos modificados y conserva las rutas de los archivos.
3. Si actualizas sobre una carpeta existente, elimina `build` (solo los archivos generados de compilación) para evitar rutas antiguas de CMake.
4. Ejecuta `CMake: Configure` y verifica `>>> Building APP = examen`. Después ejecuta Build y carga el programa con tu procedimiento habitual.
5. Se conserva la ruta CMSIS_ROOT de tu CMakeLists.txt original. Si en tu equipo cambió la ubicación del paquete STM32Cube, ajusta esa variable.

## Servo SG90

- TIM4 (16 bits), CH1, PB6 / AF2 (D10 en el conector Arduino de la NUCLEO-F411RE).
- TIM2 permanece para el LED de estado; PA7 permanece para EXTI7 del acelerómetro. No se usa un canal de captura de entrada para el acelerómetro: su INT1 ya avisa que hay datos.
- Reloj nominal de TIM4: 100 MHz; PSC = 99; ARR = 19999; tick = 1 us; periodo = 20 ms; frecuencia = 50 Hz.
- PWM1, polaridad alta. CCR1 define la duración del pulso: 1000 a 2000 us (rango nominal, pendiente de calibración física).
- Arranca a 90 grados (1500 us). `servoenable 0` pone CCR1 en cero sin detener el contador; `servoenable 1` recupera el último ángulo. La orden se aplica con preload al siguiente periodo. Apagar pulsos no equivale a cortar la alimentación.
- `servoang 0..180`, `servoenable 0|1`, `servoget`. El ángulo mostrado es el ordenado, no medido.
- El PWM lo genera el hardware, sin nuevas ISR ni DMA. No se añade un estado a la FSM.

## Cambios adicionales pequeños

- ADXL345: ODR de 800 Hz (BW_RATE=0x0D), límite indicado por el fabricante para I2C a 400 kHz. El sensor no ofrece 1000 Hz de ODR nativo. Esta desviación debe ser aceptada por el profesor. No se cambió la interfaz I2C ni el pin INT1.
- CAPTURA: solo la ISR de EXTI habilita cada lectura, se cuenta el número de flancos, se limpia la bandera en una sección crítica breve y se presentan tiempo y frecuencia efectiva aproximada. No se usa polling de PA7 como respaldo. La frecuencia se calcula con 511 intervalos entre la primera y última muestra; el tiempo de HAL tiene resolución de 1 ms. No se garantiza la ausencia de pérdidas de muestras.
- RTC: validación de entradas numéricas, fechas reales y años bisiestos; lectura de hora tanto si el RTC estaba en modo de 12 como de 24 horas. El escaneo I2C se hace a 100 kHz y después vuelve a 400 kHz. Se conserva el bus compartido con el cambio de velocidad por transacción; la compatibilidad del DS1307 cuando otros dispositivos usan 400 kHz sigue sin estar garantizada por especificación.
- OLED: muestra el ángulo ordenado y estado del servo; si falla el envío, la FSM reintenta la inicialización en el siguiente refresco. Se conserva la fuente, el framebuffer y la dirección.
- Se conservan main.c, system.c, heartbeat.c, uart_dma.c, mco.c y los controladores HAL originales.

## Pruebas sugeridas por terminal

```
help
servoget
servoang 45
servoang 90
servoang 135
servoenable 0
servoget
servoenable 1
servoang hola
servoang 181
capture
dump
i2cscan
gettime
getdate
```

`settime hh mm ss` y `setdate dd mm aa` conservan la sintaxis original. `setdate` acepta año 26 o 2026. No envíes `dump` hasta que aparezca `CAPTURA LISTA`.

## Alcance de la validación

Se hizo revisión estática y una prueba en GCC de escritorio con HAL, I2C, reloj y UART simulados. Pasaron las pruebas de valores PWM, comandos y validación, RTC BCD/calendario y modos de hora, escaneo, 512 eventos EXTI simulados con captura y volcado, timeout y error OLED. Esto no es una compilación ARM ni una prueba de la placa. El ZIP original depende de las cabeceras CMSIS/HAL de tu instalación y aquí no estaba disponible el compilador arm-none-eabi-gcc. La compilación final y el funcionamiento físico deben comprobarse en tu equipo.
