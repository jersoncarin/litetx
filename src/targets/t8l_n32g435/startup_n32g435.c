/* Vector table and reset handler. The app is linked at 0x08006000, behind the
 * 24 KB factory bootloader (see n32g435_app.ld). */

#include <stdint.h>
#include "n32g43x.h"
#include "target_t8l_n32g435.h"

#define WEAK_ALIAS    __attribute__((weak, alias("Default_Handler")))
#define N32_IRQ_COUNT 66
#define N32_APP_VTOR  0x08006000UL

/* Kept across soft/watchdog resets so n32_init() can report CPU faults */
volatile uint32_t g_n32_fault_magic __attribute__((section(".noinit")));
volatile uint32_t g_n32_fault_code __attribute__((section(".noinit")));

extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
extern int main(void);
extern void n32_systick_inc_1ms(void);

void Reset_Handler(void);
void Default_Handler(void);
void SysTick_Handler(void);

void NMI_Handler(void) WEAK_ALIAS;
void HardFault_Handler(void) WEAK_ALIAS;
void MemManage_Handler(void) WEAK_ALIAS;
void BusFault_Handler(void) WEAK_ALIAS;
void UsageFault_Handler(void) WEAK_ALIAS;
void SVC_Handler(void) WEAK_ALIAS;
void DebugMon_Handler(void) WEAK_ALIAS;
void PendSV_Handler(void) WEAK_ALIAS;

/* Active peripheral IRQ handlers (slots match N32G43x IRQn table) */
void USB_HP_IRQHandler(void) WEAK_ALIAS;    /* IRQ 20 */
void USB_LP_IRQHandler(void) WEAK_ALIAS;    /* IRQ 21 */
void USART1_IRQHandler(void) WEAK_ALIAS;    /* IRQ 37 */
void USBWakeUp_IRQHandler(void) WEAK_ALIAS; /* IRQ 42 */

typedef void (*vector_t)(void);

__attribute__((section(".isr_vector"), used)) const vector_t g_vectors[16 + N32_IRQ_COUNT] = {
    (vector_t)(uintptr_t)&_estack,
    Reset_Handler,
    NMI_Handler,
    HardFault_Handler,
    MemManage_Handler,
    BusFault_Handler,
    UsageFault_Handler,
    0,
    0,
    0,
    0,
    SVC_Handler,
    DebugMon_Handler,
    0,
    PendSV_Handler,
    SysTick_Handler,
    [16 ... 35] = Default_Handler,
    [36] = USB_HP_IRQHandler,
    [37] = USB_LP_IRQHandler,
    [38 ... 52] = Default_Handler,
    [53] = USART1_IRQHandler,
    [54 ... 57] = Default_Handler,
    [58] = USBWakeUp_IRQHandler,
    [59 ... 16 + N32_IRQ_COUNT - 1] = Default_Handler,
};

void SysTick_Handler(void)
{
    n32_systick_inc_1ms();
}

void Reset_Handler(void)
{
    uint32_t *src = &_sidata;
    for (uint32_t *dst = &_sdata; dst < &_edata;) *dst++ = *src++;
    for (uint32_t *dst = &_sbss; dst < &_ebss;) *dst++ = 0U;

    /* enable FPU (CP10/CP11) before any C code uses -mfloat-abi=hard */
    *(volatile uint32_t *)0xE000ED88UL |= (0xFUL << 20);
    /* point vector table to app slot behind the 24 KB bootloader */
    *(volatile uint32_t *)0xE000ED08UL = N32_APP_VTOR;
    __asm volatile("dsb\n isb");

    (void)main();
    for (;;) {}
}

void Default_Handler(void)
{
    /* Silence buzzer immediately and reboot instead of stalling 3 s for IWDG */
    TIM3->CCDAT4 = 0U;
    TIM3->EVTGEN = TIM_EVT_SRC_UPDATE;
    TIM3->CTRL1 &= (uint16_t)(~TIM_CTRL1_CNTEN);
    g_n32_fault_magic = N32_FAULT_MAGIC;
    g_n32_fault_code = LTX_RESET_FAULT;
    NVIC_SystemReset();
    for (;;) {}
}
