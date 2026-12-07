#include <stdint.h>
#include "stm32f411xe.h"
#include "stm32f4xx.h"

void init_gpio(void);
void init_exti13(void);
uint8_t numero = 0;

int main(void){

    init_gpio();
    init_exti13();

    while (1) {
    
    }
    return 0;

}
void init_gpio(void){
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN; // Enable GPIOC clock
    GPIOC->MODER &= ~(GPIO_MODER_MODE13); // Set PC13 as input
    GPIOC->PUPDR &= ~(GPIO_PUPDR_PUPD13); // No pull-up, no pull-down
}
void init_exti13(void){
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN; // Enable SYSCFG clock
    SYSCFG->EXTICR[3] &= ~(SYSCFG_EXTICR4_EXTI13); // Clear EXTI13 configuration
    SYSCFG->EXTICR[3] |= (SYSCFG_EXTICR4_EXTI13_PC); // Set EXTI13 to PC13

    EXTI->IMR |= EXTI_IMR_IM13; // Unmask EXTI13
    EXTI->FTSR |= EXTI_FTSR_TR13; // Trigger on falling edge
    EXTI->RTSR &= ~(EXTI_RTSR_TR13); // Disable rising edge trigger
    EXTI->SWIER &= ~(EXTI_SWIER_SWIER13); // Disable software interrupt trigger
    EXTI->PR|= EXTI_PR_PR13; // Clear pending interrupt flag for EXTI13
    
    NVIC_EnableIRQ(EXTI15_10_IRQn); // Enable EXTI15_10 interrupt in NVIC
}
void EXTI15_10_IRQHandler(void){
    
    if(EXTI->PR & EXTI_PR_PR13){ // Check if EXTI13 triggered the interrupt
       
        EXTI->PR |= EXTI_PR_PR13; // Clear pending interrupt flag for EXTI13
        numero++;

    }
}