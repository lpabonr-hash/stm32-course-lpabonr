#include <stdint.h>
#include "stm32f411xe.h"
#include "stm32f4xx.h"
void init_TIM5 (void);
void init_gpio (void);
void init_TIM11 (void);
int main(void){
    init_TIM5();
    init_gpio();
    init_TIM11();
    while (1) {
    }
    return 0;
}   
void init_gpio(void){
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN; // Enable GPIOC clock
    GPIOC->MODER &= ~(GPIO_MODER_MODE6); // Clear mode for PC6
    GPIOC->MODER |= (0b01 << GPIO_MODER_MODE6_Pos); // Set PC6 as output
    GPIOC->AFR[0] &= ~(GPIO_AFRL_AFSEL6); // Clear alternate function for PC6
    GPIOC->AFR[0] |= (0b0010 << GPIO_AFRL_AFSEL6_Pos); // Set alternate function 2 (TIM5_CH1) for PC6
    GPIOC->PUPDR &= ~(GPIO_PUPDR_PUPD6); // No pull-up, no pull-down

    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN; // Enable GPIOA clock
    GPIOA->MODER &= ~(0b11 << GPIO_MODER_MODE5_Pos); // Limpiamos la posicion 5
    GPIOA->MODER |= (0b01 << GPIO_MODER_MODE5_Pos);
    GPIOA->OTYPER &= ~(0b1 << GPIO_OTYPER_OT5_Pos); // Configuramos el pin como push-pull
    GPIOA->OSPEEDR &= ~(0b11 << GPIO_OSPEEDR_OSPEED5_Pos); // Limpiamos la posicion 5
    GPIOA->OSPEEDR |= (0b10 << GPIO_OSPEEDR_OSPEED5_Pos); // Configuramos la velocidad a alta
    GPIOA->PUPDR &= ~(0b11 << GPIO_PUPDR_PUPD5_Pos); // Limpiamos la posicion 5
    GPIOA->ODR |= (GPIO_ODR_OD5); // Encendemos el LED
}
void init_TIM5(void){
    RCC->APB1ENR |= RCC_APB1ENR_TIM5EN; // Enable TIM5 clock
    TIM5->PSC = 1600 - 1; // Set prescaler to 1600-1
    TIM5->ARR = 25000 - 1; // Set auto-reload value to 25000-1
    TIM5->CCR1 = 12500; // Set compare value for 50% duty cycle
    TIM5->CCMR1 &= ~(TIM_CCMR1_OC1M); // Clear output compare mode for channel 1
    TIM5->CCMR1 |= (0b110 << TIM_CCMR1_OC1M_Pos); // Set output compare mode to PWM mode
    TIM5->CCMR1 |= TIM_CCMR1_OC1PE; // Enable
    TIM5->CCER |= TIM_CCER_CC1E; // Enable output for channel 1
    TIM5->EGR |= TIM_EGR_UG; // Generate an update event to load the prescaler value
    TIM5->CR1 |= TIM_CR1_CEN; // Enable TIM5
}
void init_TIM11(void){
    RCC->APB2ENR |= RCC_APB2ENR_TIM11EN; // Enable TIM11 clock
    TIM11->PSC = 1600 - 1; // Set prescaler to 1600-1
    TIM11->ARR = 2500 - 1; // Set auto-reload value to 25000-1
    TIM11->DIER |= TIM_DIER_UIE; // Enable update interrupt

    TIM11->CR1 |= TIM_CR1_ARPE; // Enable auto-reload preload
    TIM11->CR1 &= ~(TIM_CR1_DIR); // Set counting direction to up
    TIM11->SR &= ~(TIM_SR_UIF); // Clear update interrupt flag
    NVIC_EnableIRQ(TIM1_TRG_COM_TIM11_IRQn); // Enable TIM11 interrupt in NVIC
    TIM11->CR1 |= TIM_CR1_CEN; // Enable TIM11
}
void TIM1_TRG_COM_TIM11_IRQHandler(void){
    if (TIM11->SR & TIM_SR_UIF) { // Check if update interrupt flag is set
        TIM11->SR &= ~TIM_SR_UIF; // Clear update interrupt flag
        GPIOA->ODR ^= GPIO_ODR_OD5; // Toggle the state of the LED on PA5
    }
}

