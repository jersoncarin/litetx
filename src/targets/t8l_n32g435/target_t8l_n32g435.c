/* HAL for the RadioMaster T8L (N32G435) built on the NationsTech N32G43x SDK. */

#include "target_t8l_n32g435.h"
#include "n32g43x.h"
#include <string.h>

#define N32_SYSCLK_HZ           96000000UL
#define N32_TIM3_TICK_HZ        1000000UL
#define N32_TIM3_PSC            47U /* APB1 timer clock is 48 MHz (APB1 24 MHz x2) */
#define N32_UART1_RX_SZ         1024U
#define N32_UART1_TX_SZ         1024U
#define N32_ADC_READY_LOOPS     200000UL
#define N32_UART_TXC_LOOPS      100000UL
#define N32_UART_TX_WAIT_MS     200U
#define N32_ELRS_BOOT_PULSE_MS  50U
#define N32_ELRS_BOOT_SETUP_MS  10U   /* GPIO0 / UART settle time before raising EN */
#define N32_ELRS_OFF_MIN_MS     50U   /* minimum off-time before re-enabling ELRS power */
#define N32_IWDG_RELOAD_3S      3750U /* LSI ~40 kHz / 32 = 1250 Hz -> ~3.0 s */
#define N32_FLASH_STORAGE_SIZE  (N32_FLASH_DFU_FLAG_PAGE - N32_FLASH_STORAGE_BASE)
#define N32_DFU_FLAG_WORD_ENTER 0x00015A59UL /* byte 1 = 0x5A enters factory bootloader */
#define N32_DFU_FLAG_WORD_APP   0x0001A559UL /* byte 1 = 0xA5 boots app directly */

uint32_t SystemCoreClock = N32_SYSCLK_HZ;

static GPIO_Module *const k_gpio_ports[4] = { GPIOA, GPIOB, GPIOC, GPIOD };

static volatile uint32_t g_systick_ms = 0;
static volatile uint16_t g_adc_dma_buf[LTX_ADC_COUNT] = { 2048, 2048, 2048, 2048, 2048, 4095, 1450, 4095 };

static uint8_t g_uart1_rx_ring[N32_UART1_RX_SZ];
static volatile uint16_t g_uart1_rx_head = 0;
static volatile uint16_t g_uart1_rx_tail = 0;

static uint8_t g_uart1_tx_ring[N32_UART1_TX_SZ];
static volatile uint16_t g_uart1_tx_head = 0;
static volatile uint16_t g_uart1_tx_tail = 0;
static uint32_t g_uart1_baud = LTX_INT_CRSF_BAUD;
static bool g_int_rf_powered = false;
static bool g_int_rf_was_on = false;
static uint32_t g_int_rf_off_ms = 0;

static volatile bool g_reset_req = false;
static volatile uint32_t g_reset_at_ms = 0;
static uint8_t g_reset_reason = LTX_RESET_UNKNOWN;

static void n32_buzzer_stop(void);

void n32_systick_inc_1ms(void)
{
    g_systick_ms++;
}

void n32_delay_ms(uint32_t ms)
{
    uint32_t start = g_systick_ms;
    while ((uint32_t)(g_systick_ms - start) < ms) {
        IWDG_ReloadKey();
    }
}

/* HSI 16 MHz / 2 * 12 = 96 MHz, AHB 96 MHz, APB1 24 MHz (timers 48 MHz), APB2 48 MHz */
static void n32_clock_init(void)
{
    RCC_DeInit();
    RCC_EnableHsi(ENABLE);
    if (RCC_WaitHsiStable() != SUCCESS) {
        NVIC_SystemReset();
    }

    /* Main regulator 1.1 V required for SYSCLK >= 64 MHz (from N32G43x system_n32g43x.c) */
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_PWR, ENABLE);
    if ((PWR->CTRL1 & PWR_CTRL1_MRSEL) == PWR_CTRL1_MRSEL2) {
        PWR->CTRL1 |= PWR_CTRL1_MRSEL1;
    }

    if ((FLASH->AC & FLASH_AC_LVMF) != RESET) {
        FLASH->AC &= (uint32_t)(~FLASH_AC_LVMEN);
    }
    FLASH_SetLatency(FLASH_LATENCY_3);
    FLASH_PrefetchBufSet(FLASH_PrefetchBuf_EN);
    FLASH_iCacheCmd(FLASH_iCache_EN);

    RCC_ConfigHclk(RCC_SYSCLK_DIV1);
    RCC_ConfigPclk1(RCC_HCLK_DIV4);
    RCC_ConfigPclk2(RCC_HCLK_DIV2);

    RCC_ConfigPll(RCC_PLL_HSI_PRE_DIV2, RCC_PLL_MUL_12, RCC_PLLDIVCLK_DISABLE);
    RCC_EnablePll(ENABLE);
    while (RCC_GetFlagStatus(RCC_CTRL_FLAG_PLLRDF) == RESET) {}

    RCC_ConfigSysclk(RCC_SYSCLK_SRC_PLLCLK);
    while (RCC_GetSysclkSrc() != 0x0CU) {}

    SystemCoreClock = N32_SYSCLK_HZ;
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);
    (void)SysTick_Config(SystemCoreClock / 1000UL);
    NVIC_SetPriority(SysTick_IRQn, 2);
}

static void n32_gpio_init(void)
{
    GPIO_InitType g;

    RCC_EnableAHBPeriphClk(RCC_AHB_PERIPH_DMA | RCC_AHB_PERIPH_ADC, ENABLE);
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_TIM3 | RCC_APB1_PERIPH_PWR, ENABLE);
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_AFIO | RCC_APB2_PERIPH_GPIOA | RCC_APB2_PERIPH_GPIOB |
                                RCC_APB2_PERIPH_GPIOC | RCC_APB2_PERIPH_GPIOD | RCC_APB2_PERIPH_USART1,
                            ENABLE);

    /* Analog inputs: PA0..PA4, PA6, PA7, PB0 */
    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_6 | GPIO_PIN_7;
    g.GPIO_Mode = GPIO_Mode_Analog;
    GPIO_InitPeripheral(GPIOA, &g);

    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_0;
    g.GPIO_Mode = GPIO_Mode_Analog;
    GPIO_InitPeripheral(GPIOB, &g);

    /* LEDs low before enabling outputs */
    GPIO_ResetBits(GPIOA, GPIO_PIN_15);
    GPIO_ResetBits(GPIOB, GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5);
    GPIO_ResetBits(GPIOD, GPIO_PIN_14 | GPIO_PIN_15);

    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_15;
    g.GPIO_Mode = GPIO_Mode_Out_PP;
    g.GPIO_Slew_Rate = GPIO_Slew_Rate_Low;
    GPIO_InitPeripheral(GPIOA, &g);

    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5;
    g.GPIO_Mode = GPIO_Mode_Out_PP;
    g.GPIO_Slew_Rate = GPIO_Slew_Rate_Low;
    GPIO_InitPeripheral(GPIOB, &g);

    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_14 | GPIO_PIN_15;
    g.GPIO_Mode = GPIO_Mode_Out_PP;
    g.GPIO_Slew_Rate = GPIO_Slew_Rate_Low;
    GPIO_InitPeripheral(GPIOD, &g);

    /* Soft-power latch PB9 (starts low; core latches high after power-on hold) */
    GPIO_ResetBits(GPIOB, GPIO_PIN_9);
    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_9;
    g.GPIO_Mode = GPIO_Mode_Out_PP;
    g.GPIO_Slew_Rate = GPIO_Slew_Rate_High;
    GPIO_InitPeripheral(GPIOB, &g);

    /* Internal ELRS control: PB13 EN and PB14 GPIO0 both low while powered off to avoid back-powering */
    GPIO_ResetBits(GPIOB, GPIO_PIN_13 | GPIO_PIN_14);
    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_13 | GPIO_PIN_14;
    g.GPIO_Mode = GPIO_Mode_Out_PP;
    g.GPIO_Slew_Rate = GPIO_Slew_Rate_Low;
    GPIO_InitPeripheral(GPIOB, &g);

    /* Switches and M button (active-low with pull-ups) */
    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_2 | GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12;
    g.GPIO_Mode = GPIO_Mode_Input;
    g.GPIO_Pull = GPIO_Pull_Up;
    GPIO_InitPeripheral(GPIOB, &g);

    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_5;
    g.GPIO_Mode = GPIO_Mode_Input;
    g.GPIO_Pull = GPIO_Pull_Up;
    GPIO_InitPeripheral(GPIOA, &g);

    /* Charger sense PC14 and Power key PC15 (external biasing, no pull) */
    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_14 | GPIO_PIN_15;
    g.GPIO_Mode = GPIO_Mode_Input;
    g.GPIO_Pull = GPIO_No_Pull;
    GPIO_InitPeripheral(GPIOC, &g);

    /* Buzzer PWM: PB1 AF2 = TIM3_CH4 */
    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_1;
    g.GPIO_Mode = GPIO_Mode_AF_PP;
    g.GPIO_Current = GPIO_DC_8mA;
    g.GPIO_Alternate = GPIO_AF2_TIM3;
    GPIO_InitPeripheral(GPIOB, &g);

    /* Internal ELRS UART: start high-Z analog until RF power is enabled */
    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_9 | GPIO_PIN_10;
    g.GPIO_Mode = GPIO_Mode_Analog;
    g.GPIO_Pull = GPIO_No_Pull;
    GPIO_InitPeripheral(GPIOA, &g);
}

static void n32_uart1_pins_enable(void)
{
    GPIO_InitType g;

    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_9 | GPIO_PIN_10;
    g.GPIO_Mode = GPIO_Mode_AF_PP;
    g.GPIO_Pull = GPIO_Pull_Up;
    g.GPIO_Alternate = GPIO_AF4_USART1;
    GPIO_InitPeripheral(GPIOA, &g);
}

static void n32_uart1_pins_disable(void)
{
    GPIO_InitType g;

    NVIC_DisableIRQ(USART1_IRQn);
    USART_ConfigInt(USART1, USART_INT_TXDE, DISABLE);
    USART_ConfigInt(USART1, USART_INT_RXDNE, DISABLE);
    USART_Enable(USART1, DISABLE);

    g_uart1_rx_head = 0;
    g_uart1_rx_tail = 0;
    g_uart1_tx_head = 0;
    g_uart1_tx_tail = 0;

    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_9 | GPIO_PIN_10;
    g.GPIO_Mode = GPIO_Mode_Analog;
    g.GPIO_Pull = GPIO_No_Pull;
    GPIO_InitPeripheral(GPIOA, &g);
}

static void n32_adc_init(void)
{
    DMA_InitType dma;
    ADC_InitType adc;

    /* ADC clock 12 MHz (AHB/8) and internal 1 MHz calibration clock (HSI 16 MHz / 16) */
    ADC_ConfigClk(ADC_CTRL3_CKMOD_AHB, RCC_ADCHCLK_DIV8);
    RCC_ConfigAdc1mClk(RCC_ADC1MCLK_SRC_HSI, RCC_ADC1MCLK_DIV16);

    DMA_DeInit(DMA_CH1);
    DMA_StructInit(&dma);
    dma.PeriphAddr = (uint32_t)&ADC->DAT;
    dma.MemAddr = (uint32_t)g_adc_dma_buf;
    dma.Direction = DMA_DIR_PERIPH_SRC;
    dma.BufSize = LTX_ADC_COUNT;
    dma.PeriphInc = DMA_PERIPH_INC_DISABLE;
    dma.DMA_MemoryInc = DMA_MEM_INC_ENABLE;
    dma.PeriphDataSize = DMA_PERIPH_DATA_SIZE_HALFWORD;
    dma.MemDataSize = DMA_MemoryDataSize_HalfWord;
    dma.CircularMode = DMA_MODE_CIRCULAR;
    dma.Priority = DMA_PRIORITY_HIGH;
    dma.Mem2Mem = DMA_M2M_DISABLE;
    DMA_Init(DMA_CH1, &dma);
    DMA_RequestRemap(DMA_REMAP_ADC1, DMA, DMA_CH1, ENABLE);
    DMA_EnableChannel(DMA_CH1, ENABLE);

    ADC_DeInit(ADC);
    ADC_InitStruct(&adc);
    adc.MultiChEn = ENABLE;
    adc.ContinueConvEn = ENABLE;
    adc.ExtTrigSelect = ADC_EXT_TRIGCONV_NONE;
    adc.DatAlign = ADC_DAT_ALIGN_R;
    adc.ChsNumber = LTX_ADC_COUNT;
    ADC_Init(ADC, &adc);

    /* Scan order matches ltx_adc_ch_t */
    ADC_ConfigRegularChannel(ADC, ADC_CH_1_PA0, 1, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC, ADC_CH_2_PA1, 2, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC, ADC_CH_3_PA2, 3, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC, ADC_CH_4_PA3, 4, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC, ADC_CH_5_PA4, 5, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC, ADC_CH_7_PA6, 6, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC, ADC_CH_8_PA7, 7, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC, ADC_CH_9_PB0, 8, ADC_SAMP_TIME_55CYCLES5);

    ADC_EnableDMA(ADC, ENABLE);
    ADC_Enable(ADC, ENABLE);

    uint32_t wait = N32_ADC_READY_LOOPS;
    while (ADC_GetFlagStatusNew(ADC, ADC_FLAG_RDY) == RESET && wait-- > 0UL) {}
    ADC_StartCalibration(ADC);
    wait = N32_ADC_READY_LOOPS;
    while (ADC_GetCalibrationStatus(ADC) != RESET && wait-- > 0UL) {}

    ADC_EnableSoftwareStartConv(ADC, ENABLE);
}

static void n32_buzzer_init(void)
{
    TIM_TimeBaseInitType tb;
    OCInitType oc;

    TIM_InitTimBaseStruct(&tb);
    tb.Prescaler = N32_TIM3_PSC;
    tb.CntMode = TIM_CNT_MODE_UP;
    tb.Period = 369U; /* 2.7 kHz default, stopped */
    tb.ClkDiv = TIM_CLK_DIV1;
    TIM_InitTimeBase(TIM3, &tb);

    TIM_InitOcStruct(&oc);
    oc.OcMode = TIM_OCMODE_PWM1;
    oc.OutputState = TIM_OUTPUT_STATE_ENABLE;
    oc.Pulse = 0U;
    oc.OcPolarity = TIM_OC_POLARITY_HIGH;
    TIM_InitOc4(TIM3, &oc);

    TIM_ConfigOc4Preload(TIM3, TIM_OC_PRE_LOAD_ENABLE);
    TIM_ConfigArPreload(TIM3, ENABLE);
    n32_buzzer_stop();
}

static void n32_uart1_config(uint32_t baud)
{
    USART_InitType u;
    NVIC_InitType nvic;

    if (baud == 0UL) baud = LTX_INT_CRSF_BAUD;

    /* Let queued TX bytes and the shift register finish before changing baud */
    if ((USART1->CTRL1 & USART_CTRL1_UEN) != 0UL) {
        uint32_t t0 = g_systick_ms;
        while (g_uart1_tx_tail != g_uart1_tx_head && (uint32_t)(g_systick_ms - t0) < N32_UART_TX_WAIT_MS) {
            IWDG_ReloadKey();
        }
        uint32_t wait = N32_UART_TXC_LOOPS;
        while (USART_GetFlagStatus(USART1, USART_FLAG_TXC) == RESET && wait-- > 0UL) {}
    }

    NVIC_DisableIRQ(USART1_IRQn);
    USART_ConfigInt(USART1, USART_INT_TXDE, DISABLE);
    USART_ConfigInt(USART1, USART_INT_RXDNE, DISABLE);
    USART_Enable(USART1, DISABLE);

    g_uart1_rx_head = 0;
    g_uart1_rx_tail = 0;
    g_uart1_tx_head = 0;
    g_uart1_tx_tail = 0;

    USART_StructInit(&u);
    u.BaudRate = baud;
    u.WordLength = USART_WL_8B;
    u.StopBits = USART_STPB_1;
    u.Parity = USART_PE_NO;
    u.HardwareFlowControl = USART_HFCTRL_NONE;
    u.Mode = USART_MODE_RX | USART_MODE_TX;
    USART_Init(USART1, &u);

    nvic.NVIC_IRQChannel = USART1_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 1;
    nvic.NVIC_IRQChannelSubPriority = 0;
    nvic.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&nvic);

    USART_ConfigInt(USART1, USART_INT_RXDNE, ENABLE);
    USART_Enable(USART1, ENABLE);
}

static void n32_iwdg_init(void)
{
    IWDG_WriteConfig(IWDG_WRITE_ENABLE);
    IWDG_SetPrescalerDiv(IWDG_PRESCALER_DIV32);
    IWDG_CntReload(N32_IWDG_RELOAD_3S);
    IWDG_ReloadKey();
    IWDG_Enable();
}

static bool n32_flash_write_dfu_word(uint32_t word)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    IWDG_ReloadKey();
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_STS_CLRFLAG);
    bool ok = (FLASH_EraseOnePage(N32_FLASH_DFU_FLAG_PAGE) == FLASH_COMPL);
    if (ok) {
        ok = (FLASH_ProgramWord(N32_FLASH_DFU_FLAG_PAGE, word) == FLASH_COMPL) &&
             (*(volatile uint32_t *)(uintptr_t)N32_FLASH_DFU_FLAG_PAGE == word);
    }
    FLASH_Lock();
    if (primask == 0UL) __enable_irq();
    return ok;
}

static void n32_capture_reset_reason(void)
{
    if (g_n32_fault_magic == N32_FAULT_MAGIC) {
        g_reset_reason = (uint8_t)g_n32_fault_code;
        g_n32_fault_magic = 0UL;
        g_n32_fault_code = 0UL;
    } else if (RCC_GetFlagStatus(RCC_CTRLSTS_FLAG_IWDGRSTF) != RESET) {
        g_reset_reason = LTX_RESET_IWDG;
    } else if (RCC_GetFlagStatus(RCC_CTRLSTS_FLAG_WWDGRSTF) != RESET) {
        g_reset_reason = LTX_RESET_WWDG;
    } else if (RCC_GetFlagStatus(RCC_LDCTRL_FLAG_BORRSTF) != RESET) {
        g_reset_reason = LTX_RESET_BOR;
    } else if (RCC_GetFlagStatus(RCC_CTRLSTS_FLAG_LPWRRSTF) != RESET) {
        g_reset_reason = LTX_RESET_LPWR;
    } else if (RCC_GetFlagStatus(RCC_CTRLSTS_FLAG_SFTRSTF) != RESET) {
        g_reset_reason = LTX_RESET_SOFT;
    } else if (RCC_GetFlagStatus(RCC_CTRLSTS_FLAG_PORRSTF) != RESET) {
        g_reset_reason = LTX_RESET_POR;
    } else if (RCC_GetFlagStatus(RCC_CTRLSTS_FLAG_PINRSTF) != RESET) {
        g_reset_reason = LTX_RESET_PIN;
    } else {
        g_reset_reason = LTX_RESET_UNKNOWN;
    }
    RCC_ClrFlag();
}

static uint8_t n32_reset_reason(void)
{
    return g_reset_reason;
}

static void n32_init(void)
{
    __disable_irq();
    SCB->VTOR = N32_APP_BASE;
    /* Clear any IRQs (e.g. TIM1 / USB) left enabled or pending by the factory bootloader */
    SysTick->CTRL = 0UL;
    SysTick->VAL = 0UL;
    for (uint32_t i = 0; i < 3U; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFUL;
        NVIC->ICPR[i] = 0xFFFFFFFFUL;
    }

    /* Read hardware reset flags before RCC_DeInit() touches clocks */
    n32_capture_reset_reason();
    n32_clock_init();
    n32_usb_init_off();
    n32_gpio_init();
    n32_adc_init();
    n32_buzzer_init();
    g_uart1_baud = LTX_INT_CRSF_BAUD;
    n32_iwdg_init();

    /* Clear post-update 0x5A/0xFF marker so the next reboot does not drop back into DFU */
    uint8_t dfu_flag = (uint8_t)((*(volatile uint32_t *)(uintptr_t)N32_FLASH_DFU_FLAG_PAGE >> 8) & 0xFFUL);
    if (dfu_flag == 0x5AU || dfu_flag == 0xFFU) {
        (void)n32_flash_write_dfu_word(N32_DFU_FLAG_WORD_APP);
    }

    /* The factory bootloader executes cpsid i before jumping to 0x08006000 */
    __enable_irq();
}

void USART1_IRQHandler(void)
{
    uint32_t sts = USART1->STS;

    if ((sts & (USART_FLAG_RXDNE | USART_FLAG_OREF | USART_FLAG_FEF | USART_FLAG_NEF)) != 0UL) {
        uint8_t b = (uint8_t)USART1->DAT;
        if ((sts & (USART_FLAG_RXDNE | USART_FLAG_FEF | USART_FLAG_NEF)) == USART_FLAG_RXDNE) {
            uint16_t next = (uint16_t)((g_uart1_rx_head + 1U) % N32_UART1_RX_SZ);
            if (next != g_uart1_rx_tail) {
                g_uart1_rx_ring[g_uart1_rx_head] = b;
                g_uart1_rx_head = next;
            }
        }
    }

    if ((sts & USART_FLAG_TXDE) != 0UL && (USART1->CTRL1 & USART_CTRL1_TXDEIEN) != 0UL) {
        if (g_uart1_tx_tail != g_uart1_tx_head) {
            USART1->DAT = g_uart1_tx_ring[g_uart1_tx_tail];
            g_uart1_tx_tail = (uint16_t)((g_uart1_tx_tail + 1U) % N32_UART1_TX_SZ);
        } else {
            USART_ConfigInt(USART1, USART_INT_TXDE, DISABLE);
        }
    }
}

static uint32_t n32_millis(void)
{
    return g_systick_ms;
}

/* ms counter plus the SysTick down-counter; assumes a 1 ms reload */
static uint32_t n32_micros(void)
{
    uint32_t ms, val;
    bool wrapped;
    do {
        ms = g_systick_ms;
        val = SysTick->VAL;
        wrapped = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) != 0UL;
    } while (ms != g_systick_ms);

    uint32_t reload = SysTick->LOAD & 0x00FFFFFFUL;
    uint32_t div8 = (reload + 1UL) / 8UL; /* x125/div8 = x1000/(reload+1) without 32-bit overflow */
    if ((SysTick->CTRL & SysTick_CTRL_ENABLE_Msk) == 0UL || div8 == 0UL) return ms * 1000UL;
    if (wrapped && val > reload / 2UL) ms++;
    uint32_t us = ((reload - val) * 125UL) / div8;
    if (us > 999UL) us = 999UL;
    return ms * 1000UL + us;
}

static bool n32_gpio_read(ltx_pin_t pin)
{
    if (pin.port > 3U || pin.pin > 15U) return false;
    return GPIO_ReadInputDataBit(k_gpio_ports[pin.port], (uint16_t)(1U << pin.pin)) != Bit_RESET;
}

static void n32_gpio_write(ltx_pin_t pin, bool high)
{
    if (pin.port > 3U || pin.pin > 15U) return;
    if (high) {
        GPIO_SetBits(k_gpio_ports[pin.port], (uint16_t)(1U << pin.pin));
    } else {
        GPIO_ResetBits(k_gpio_ports[pin.port], (uint16_t)(1U << pin.pin));
    }
}

/* T8L PCB ADC mapping: PA0=RV (Ele), PA1=RH (Ail, inverted), PA2=LV (Thr, inverted),
 * PA3=LH (Rud), PA4=S1 pot (inverted). */
static void n32_adc_read_all(uint16_t out_raw[LTX_ADC_COUNT])
{
    uint16_t pa0 = g_adc_dma_buf[0] & 0x0FFFU;
    uint16_t pa1 = g_adc_dma_buf[1] & 0x0FFFU;
    uint16_t pa2 = g_adc_dma_buf[2] & 0x0FFFU;
    uint16_t pa3 = g_adc_dma_buf[3] & 0x0FFFU;
    uint16_t pa4 = g_adc_dma_buf[4] & 0x0FFFU;

    out_raw[LTX_ADC_GIMBAL_RH] = (uint16_t)(4095U - pa1);
    out_raw[LTX_ADC_GIMBAL_RV] = pa0;
    out_raw[LTX_ADC_GIMBAL_LV] = (uint16_t)(4095U - pa2);
    out_raw[LTX_ADC_GIMBAL_LH] = pa3;
    out_raw[LTX_ADC_AUX_POT] = (uint16_t)(4095U - pa4);
    out_raw[LTX_ADC_LADDER_A] = g_adc_dma_buf[5] & 0x0FFFU;
    out_raw[LTX_ADC_VBAT] = g_adc_dma_buf[6] & 0x0FFFU;
    out_raw[LTX_ADC_LADDER_B] = g_adc_dma_buf[7] & 0x0FFFU;
}

static void n32_buzzer_tone(uint16_t freq_hz, uint8_t volume_pct)
{
    if (volume_pct == 0U) {
        n32_buzzer_stop();
        return;
    }
    if (freq_hz < 100U) freq_hz = 100U;
    if (volume_pct > 100U) volume_pct = 100U;

    uint32_t arr = (N32_TIM3_TICK_HZ / freq_hz) - 1UL;
    if (arr > 0xFFFFUL) arr = 0xFFFFUL;
    uint32_t pulse = ((arr + 1UL) * volume_pct) / 200UL;
    if (pulse == 0UL) pulse = 1UL;

    bool was_off = (TIM3->CTRL1 & TIM_CTRL1_CNTEN) == 0UL;
    TIM3->AR = (uint16_t)arr;
    TIM3->CCDAT4 = (uint16_t)pulse;
    if (was_off) {
        TIM_GenerateEvent(TIM3, TIM_EVT_SRC_UPDATE);
        TIM_Enable(TIM3, ENABLE);
    }
}

static void n32_buzzer_stop(void)
{
    /* Load 0 into CCR4 preload + reset CNT=0 so PWM1 drives PB1 low before stopping TIM3 */
    TIM3->CCDAT4 = 0U;
    TIM_GenerateEvent(TIM3, TIM_EVT_SRC_UPDATE);
    TIM_Enable(TIM3, DISABLE);
}

static void n32_int_rf_set_power(bool enabled)
{
    if (!enabled) {
        if (g_int_rf_powered) g_int_rf_off_ms = g_systick_ms;
        g_int_rf_powered = false;
        n32_uart1_pins_disable();
        n32_gpio_write(LTX_PIN_INT_ELRS_BOOT, false);
        n32_gpio_write(LTX_PIN_INT_ELRS_EN, false);
        return;
    }

    if (g_int_rf_powered) {
        n32_gpio_write(LTX_PIN_INT_ELRS_BOOT, true);
        n32_gpio_write(LTX_PIN_INT_ELRS_EN, true);
        return;
    }

    n32_gpio_write(LTX_PIN_INT_ELRS_EN, false);
    if (g_int_rf_was_on) {
        uint32_t off_ms = (uint32_t)(g_systick_ms - g_int_rf_off_ms);
        if (off_ms < N32_ELRS_OFF_MIN_MS) {
            n32_delay_ms(N32_ELRS_OFF_MIN_MS - off_ms);
        }
    }
    n32_gpio_write(LTX_PIN_INT_ELRS_BOOT, true);
    n32_uart1_pins_enable();
    n32_uart1_config(g_uart1_baud);
    n32_delay_ms(N32_ELRS_BOOT_SETUP_MS);
    n32_gpio_write(LTX_PIN_INT_ELRS_EN, true);
    g_int_rf_powered = true;
    g_int_rf_was_on = true;
}

static void n32_int_rf_set_baud(uint32_t baud)
{
    if (baud == 0UL) baud = LTX_INT_CRSF_BAUD;
    g_uart1_baud = baud;
    if (g_int_rf_powered) {
        n32_uart1_config(baud);
    }
}

static void n32_int_rf_enter_bootloader(void)
{
    /* Hold ESP GPIO0 (PB14) low across an EN (PB13) power cycle to enter ROM loader */
    n32_gpio_write(LTX_PIN_INT_ELRS_EN, false);
    n32_gpio_write(LTX_PIN_INT_ELRS_BOOT, false);
    n32_uart1_pins_enable();
    n32_uart1_config(g_uart1_baud);
    n32_delay_ms(N32_ELRS_BOOT_PULSE_MS);
    n32_gpio_write(LTX_PIN_INT_ELRS_EN, true);
    g_int_rf_powered = true;
    g_int_rf_was_on = true;
}

static void n32_int_rf_exit_bootloader(void)
{
    n32_gpio_write(LTX_PIN_INT_ELRS_EN, false);
    n32_gpio_write(LTX_PIN_INT_ELRS_BOOT, true);
    n32_delay_ms(N32_ELRS_BOOT_PULSE_MS);
    n32_uart1_pins_enable();
    n32_uart1_config(g_uart1_baud);
    n32_gpio_write(LTX_PIN_INT_ELRS_EN, true);
    g_int_rf_powered = true;
    g_int_rf_was_on = true;
}

static void n32_int_rf_send(const uint8_t *data, uint16_t len)
{
    if (!g_int_rf_powered || data == NULL || len == 0U) return;
    for (uint16_t i = 0; i < len; i++) {
        uint16_t next = (uint16_t)((g_uart1_tx_head + 1U) % N32_UART1_TX_SZ);
        if (next == g_uart1_tx_tail) {
            NVIC_DisableIRQ(USART1_IRQn);
            USART_ConfigInt(USART1, USART_INT_TXDE, ENABLE);
            NVIC_EnableIRQ(USART1_IRQn);
            uint32_t t0 = g_systick_ms;
            while (next == g_uart1_tx_tail && (uint32_t)(g_systick_ms - t0) < N32_UART_TX_WAIT_MS) {
                IWDG_ReloadKey();
            }
            if (next == g_uart1_tx_tail) break;
        }
        g_uart1_tx_ring[g_uart1_tx_head] = data[i];
        g_uart1_tx_head = next;
    }
    NVIC_DisableIRQ(USART1_IRQn);
    USART_ConfigInt(USART1, USART_INT_TXDE, ENABLE);
    NVIC_EnableIRQ(USART1_IRQn);
}

static uint16_t n32_int_rf_recv(uint8_t *buf, uint16_t max_len)
{
    uint16_t n = 0;
    while (g_uart1_rx_tail != g_uart1_rx_head && n < max_len) {
        buf[n++] = g_uart1_rx_ring[g_uart1_rx_tail];
        g_uart1_rx_tail = (uint16_t)((g_uart1_rx_tail + 1U) % N32_UART1_RX_SZ);
    }
    return n;
}

static bool n32_flash_load(void *blob, uint32_t size)
{
    if (size > N32_FLASH_STORAGE_SIZE) return false;
    memcpy(blob, (const void *)(uintptr_t)N32_FLASH_STORAGE_BASE, size);
    return true;
}

static bool n32_flash_save(const void *blob, uint32_t size)
{
    if (size == 0UL || size > N32_FLASH_STORAGE_SIZE) return false;
    const uint8_t *src = (const uint8_t *)blob;
    bool ok = true;
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_STS_CLRFLAG);

    uint32_t pages = (size + N32_FLASH_PAGE_SIZE - 1UL) / N32_FLASH_PAGE_SIZE;
    for (uint32_t p = 0; ok && p < pages; p++) {
        IWDG_ReloadKey();
        ok = (FLASH_EraseOnePage(N32_FLASH_STORAGE_BASE + p * N32_FLASH_PAGE_SIZE) == FLASH_COMPL);
    }

    for (uint32_t off = 0; ok && off < size; off += 4UL) {
        if ((off & 0x3FFUL) == 0UL) IWDG_ReloadKey();
        uint32_t word = 0xFFFFFFFFUL;
        memcpy(&word, src + off, (size - off < 4UL) ? size - off : 4UL);
        uint32_t addr = N32_FLASH_STORAGE_BASE + off;
        ok = (FLASH_ProgramWord(addr, word) == FLASH_COMPL) && (*(volatile uint32_t *)(uintptr_t)addr == word);
    }

    FLASH_Lock();
    if (primask == 0UL) __enable_irq();
    return ok;
}

/* MSP calls system_reset() while building its reply, so defer briefly for USB TX to drain */
void n32_reset_service(void)
{
    if (g_reset_req && (int32_t)(g_systick_ms - g_reset_at_ms) >= 0) {
        n32_usb_set_mode(LTX_USB_MODE_OFF);
        NVIC_SystemReset();
    }
}

void n32_service(void)
{
    IWDG_ReloadKey();
    n32_reset_service();
}

static void n32_system_reset(bool enter_dfu)
{
    if (enter_dfu) {
        (void)n32_flash_write_dfu_word(N32_DFU_FLAG_WORD_ENTER);
    }
    g_reset_at_ms = g_systick_ms + N32_RESET_DELAY_MS;
    g_reset_req = true;
}

static const ltx_hal_t k_t8l_n32g435_hal = {
    .target_name = "T8L-N32G435",
    .init = n32_init,
    .millis = n32_millis,
    .micros = n32_micros,
    .reset_reason = n32_reset_reason,
    .system_reset = n32_system_reset,
    .gpio_read = n32_gpio_read,
    .gpio_write = n32_gpio_write,
    .adc_read_all = n32_adc_read_all,
    .buzzer_tone = n32_buzzer_tone,
    .buzzer_stop = n32_buzzer_stop,
    .int_rf_set_power = n32_int_rf_set_power,
    .int_rf_set_baud = n32_int_rf_set_baud,
    .int_rf_enter_bootloader = n32_int_rf_enter_bootloader,
    .int_rf_exit_bootloader = n32_int_rf_exit_bootloader,
    .int_rf_send = n32_int_rf_send,
    .int_rf_recv = n32_int_rf_recv,
    .usb_set_mode = n32_usb_set_mode,
    .usb_hid_send_report = n32_usb_hid_send_report,
    .usb_vcp_send = n32_usb_vcp_send,
    .usb_vcp_recv = n32_usb_vcp_recv,
    .flash_load = n32_flash_load,
    .flash_save = n32_flash_save,
};

const ltx_hal_t *ltx_target_t8l_n32g435_get_hal(void)
{
    return &k_t8l_n32g435_hal;
}
