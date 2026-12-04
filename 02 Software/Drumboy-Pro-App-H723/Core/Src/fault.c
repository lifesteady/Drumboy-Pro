/* Custom: crash screen.
 * HardFault_Handler lives here instead of stm32h7xx_it.c (its "generate IRQ handler" box is off in
 * the .ioc, so CubeMX won't make a second one). It finds the stacked registers of whatever was
 * running and hands them to drumboy_faultReport() in Controller.cpp, which draws them. Bus, memory
 * and usage faults are switched on in main.cpp so each says what kind of fault it was; they all
 * come here too. */
#include "stm32h7xx.h"

extern void drumboy_faultReport(uint32_t* frame, uint32_t excReturn);

__attribute__((naked, used)) void fault_entry(void) {
    __asm volatile(
        " tst lr, #4            \n"
        " ite eq                \n"
        " mrseq r0, msp         \n"
        " mrsne r0, psp         \n"
        " mov r1, lr            \n"
        " ldr r2, =drumboy_faultReport \n"
        " bx r2                 \n");
}

__attribute__((naked)) void HardFault_Handler(void) { __asm volatile(" b fault_entry \n"); }
__attribute__((naked)) void MemManage_Handler(void) { __asm volatile(" b fault_entry \n"); }
__attribute__((naked)) void BusFault_Handler(void) { __asm volatile(" b fault_entry \n"); }
__attribute__((naked)) void UsageFault_Handler(void) { __asm volatile(" b fault_entry \n"); }
