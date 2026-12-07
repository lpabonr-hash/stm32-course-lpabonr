#include <stdint.h>
#include "stm32f411xe.h"
#include "stm32f4xx.h"

void init_hardware(void);   

int main(void){
init_hardware();
    while (1) {
        if (SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) { // Verifica si el contador ha llegado a cero
            GPIOB->ODR ^= (GPIO_ODR_OD8 | GPIO_ODR_OD9 | GPIO_ODR_OD6); // Cambia el estado de los LEDs
        }
        // Loop principal
    }
}
void init_hardware(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN; // Enable GPIOB clock
    GPIOB->MODER &= ~(0b11 << GPIO_MODER_MODE8_Pos); // Limpiamos la posicion 8
    GPIOB->MODER |= (0b01 << GPIO_MODER_MODE8_Pos); // Configuramos el pin como salida
    GPIOB->OTYPER &= ~(0b1 << GPIO_OTYPER_OT8_Pos); // Configuramos el pin como push-pull
    GPIOB->OSPEEDR &= ~(0b11 << GPIO_OSPEEDR_OSPEED8_Pos); // Limpiamos la posicion 8
    GPIOB->OSPEEDR |= (0b10 << GPIO_OSPEEDR_OSPEED8_Pos); // Configuramos la velocidad a alta
    GPIOB->PUPDR &= ~(0b11 << GPIO_PUPDR_PUPD8_Pos); // Limpiamos la posicion 8
    GPIOB->ODR &= ~(GPIO_ODR_OD8); // Apagamos el LED
    GPIOB->ODR |= (GPIO_ODR_OD8); // Encendemos el LED
    
    // Amarillo
    GPIOB->MODER &= ~(0b11 << GPIO_MODER_MODE9_Pos); // Limpiamos la posicion 9
    GPIOB->MODER |= (0b01 << GPIO_MODER_MODE9_Pos); // Configuramos el pin como salida
    GPIOB->OTYPER &= ~(0b1 << GPIO_OTYPER_OT9_Pos); // Configuramos el pin como push-pull
    GPIOB->OSPEEDR &= ~(0b11 << GPIO_OSPEEDR_OSPEED9_Pos); // Limpiamos la posicion 9
    GPIOB->OSPEEDR |= (0b10 << GPIO_OSPEEDR_OSPEED9_Pos); // Configuramos la velocidad a alta
    GPIOB->PUPDR &= ~(0b11 << GPIO_PUPDR_PUPD9_Pos); // Limpiamos la posicion 9
    GPIOB->ODR &= ~(GPIO_ODR_OD9); // Apagamos el LED
    GPIOB->ODR |= (GPIO_ODR_OD9); // Encendemos el LED
    
    // Rojo
    GPIOB->MODER &= ~(0b11 << GPIO_MODER_MODE6_Pos); // Limpiamos la posicion 6
    GPIOB->MODER |= (0b01 << GPIO_MODER_MODE6_Pos); // Configuramos el pin como salida
    GPIOB->OTYPER &= ~(0b1 << GPIO_OTYPER_OT6_Pos); // Configuramos el pin como push-pull
    GPIOB->OSPEEDR &= ~(0b11 << GPIO_OSPEEDR_OSPEED6_Pos); // Limpiamos la posicion 6
    GPIOB->OSPEEDR |= (0b10 << GPIO_OSPEEDR_OSPEED6_Pos); // Configuramos la velocidad a alta
    GPIOB->PUPDR &= ~(0b11 << GPIO_PUPDR_PUPD6_Pos); // Limpiamos la posicion 6
    GPIOB->ODR &= ~(GPIO_ODR_OD6); // Apagamos el LED
    GPIOB->ODR |= (GPIO_ODR_OD6); // Encendemos el LED

    SysTick->LOAD = 16000000 - 1; // Configura el valor de recarga para 1 segundo (16 MHz)
    SysTick->VAL = 0; // Reinicia el contador de SysTick
    SysTick->CTRL |= SysTick_CTRL_CLKSOURCE_Msk; // Selecciona la fuente de reloj del sistema
    SysTick->CTRL |= SysTick_CTRL_ENABLE_Msk; // Habilita el temporizador SysTick

}
