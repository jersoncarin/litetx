/* Dual-personality USB-FS driver (CDC VCP + HID joystick) for N32G435 using the
 * NationsTech USB-FS device library. */

#include "target_t8l_n32g435.h"
#include "n32g43x.h"
#include "usb_lib.h"
#include <string.h>

#define N32_USB_VCP_TX_SZ     4096U /* fits max 3072 B MSP reply in one burst */
#define N32_USB_VCP_RX_SZ     1024U
#define N32_USB_VCP_PKT_SZ    64U
#define N32_USB_HID_REPORT_SZ 17U /* 1 B buttons + 8 x 16-bit axes (988..2012 us) */
#define N32_USB_DISCONNECT_MS 20U
#define N32_UID_ADDR          0x1FFFF7C0UL

/* USB CDC class requests */
#define CDC_SET_COMM_FEATURE       0x02U
#define CDC_SET_LINE_CODING        0x20U
#define CDC_GET_LINE_CODING        0x21U
#define CDC_SET_CONTROL_LINE_STATE 0x22U

/* USB HID class descriptors and requests */
#define HID_DESC_TYPE        0x21U
#define HID_REPORT_DESC_TYPE 0x22U
#define HID_GET_PROTOCOL     0x03U
#define HID_SET_PROTOCOL     0x0BU

/* Device states */
#define USB_STATE_UNCONNECTED 0U
#define USB_STATE_ATTACHED    1U
#define USB_STATE_ADDRESSED   4U
#define USB_STATE_CONFIGURED  5U
#define USB_STATE_SUSPENDED   6U

typedef struct __attribute__((packed)) {
    uint32_t bitrate;
    uint8_t format;
    uint8_t paritytype;
    uint8_t datatype;
} n32_line_coding_t;

/* Required globals for NationsTech n32g43x_usbfs_driver */
__IO uint16_t wIstr = 0;
USB_Device Device_Table = { EP_NUM, 1 };

static ltx_usb_mode_t g_usb_mode = LTX_USB_MODE_OFF;
static volatile uint32_t g_dev_state = USB_STATE_UNCONNECTED;
static volatile uint8_t g_cdc_req = 0;
static uint32_t g_hid_protocol = 0;
static n32_line_coding_t g_line_coding = { 115200UL, 0U, 0U, 8U };

/* CDC VCP buffers */
static uint8_t g_vcp_rx_ring[N32_USB_VCP_RX_SZ];
static volatile uint16_t g_vcp_rx_head = 0;
static volatile uint16_t g_vcp_rx_tail = 0;
static volatile bool g_vcp_rx_paused = false;

static uint8_t g_vcp_tx_ring[N32_USB_VCP_TX_SZ];
static volatile uint16_t g_vcp_tx_head = 0;
static volatile uint16_t g_vcp_tx_tail = 0;
static volatile bool g_vcp_tx_busy = false;
static volatile bool g_vcp_need_zlp = false;

/* HID TX busy flag */
static volatile bool g_hid_tx_busy = false;

/* Descriptors: VID/PIDs match the factory T8L personalities for stock OS drivers */
static const uint8_t k_cdc_dev_desc[18] = {
    0x12, 0x01, 0x00, 0x02, 0x02, 0x00, 0x00, 0x40, 0xF5, 0x19, /* VID 0x19F5 */
    0x40, 0x57,                                                 /* PID 0x5740 */
    0x00, 0x02, 0x01, 0x02, 0x03, 0x01,
};

static const uint8_t k_cdc_cfg_desc[67] = {
    0x09,
    0x02,
    0x43,
    0x00,
    0x02,
    0x01,
    0x00,
    0xC0,
    0x32,
    /* IF0: CDC Communication */
    0x09,
    0x04,
    0x00,
    0x00,
    0x01,
    0x02,
    0x02,
    0x01,
    0x00,
    0x05,
    0x24,
    0x00,
    0x10,
    0x01, /* Header */
    0x05,
    0x24,
    0x01,
    0x00,
    0x01, /* Call Management */
    0x04,
    0x24,
    0x02,
    0x02, /* ACM */
    0x05,
    0x24,
    0x06,
    0x00,
    0x01, /* Union */
    0x07,
    0x05,
    0x82,
    0x03,
    0x08,
    0x00,
    0xFF, /* EP2 INT IN */
    /* IF1: CDC Data */
    0x09,
    0x04,
    0x01,
    0x00,
    0x02,
    0x0A,
    0x00,
    0x00,
    0x00,
    0x07,
    0x05,
    0x03,
    0x02,
    0x40,
    0x00,
    0x00, /* EP3 BULK OUT */
    0x07,
    0x05,
    0x81,
    0x02,
    0x40,
    0x00,
    0x00, /* EP1 BULK IN */
};

static const uint8_t k_hid_dev_desc[18] = {
    0x12, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x40, 0xEB, 0x03, /* VID 0x03EB */
    0x00, 0x62,                                                 /* PID 0x6200 */
    0x00, 0x02, 0x01, 0x02, 0x03, 0x01,
};

static const uint8_t k_hid_cfg_desc[34] = {
    0x09,
    0x02,
    0x22,
    0x00,
    0x01,
    0x01,
    0x00,
    0xC0,
    0x32,
    0x09,
    0x04,
    0x00,
    0x00,
    0x01,
    0x03,
    0x00,
    0x00,
    0x00,
    /* HID descriptor at offset 18 (9 bytes) */
    0x09,
    0x21,
    0x11,
    0x01,
    0x00,
    0x01,
    0x22,
    0x38,
    0x00,
    /* EP1 INT IN, 17-byte report, 2 ms interval */
    0x07,
    0x05,
    0x81,
    0x03,
    0x11,
    0x00,
    0x02,
};

/* 8 buttons + 8 x 16-bit axes (X, Y, Z, Rx, Ry, Rz, Slider, Dial), logical 988..2012 */
static const uint8_t k_hid_report_desc[56] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x08, 0x15, 0x00, 0x25, 0x01, 0x95,
    0x08, 0x75, 0x01, 0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x33, 0x09, 0x34, 0x09, 0x35,
    0x09, 0x36, 0x09, 0x37, 0x16, 0xDC, 0x03, 0x26, 0xDC, 0x07, 0x75, 0x10, 0x95, 0x08, 0x81, 0x02, 0xC0, 0xC0,
};

static const uint8_t k_str_lang[4] = { 0x04, 0x03, 0x09, 0x04 };
static const uint8_t k_str_vendor[14] = {
    14, 0x03, 'L', 0, 'i', 0, 't', 0, 'e', 0, 'T', 0, 'X', 0,
};
static const uint8_t k_str_prod_cdc[30] = {
    30, 0x03, 'L', 0,   'i', 0,   't', 0,   'e', 0,   'T', 0,   'X', 0,   ' ',
    0,  'T',  0,   '8', 0,   'L', 0,   ' ', 0,   'V', 0,   'C', 0,   'P', 0,
};
static const uint8_t k_str_prod_hid[40] = {
    40,  0x03, 'L', 0, 'i', 0, 't', 0, 'e', 0, 'T', 0, 'X', 0, ' ', 0, 'T', 0, '8', 0,
    'L', 0,    ' ', 0, 'J', 0, 'o', 0, 'y', 0, 's', 0, 't', 0, 'i', 0, 'c', 0, 'k', 0,
};
/* 24 hex UTF-16LE chars from the chip UID (2 + 48 bytes) */
static uint8_t g_str_serial[50] = { 50, 0x03 };

static USB_OneDescriptor g_cdc_dev_one = { (uint8_t *)k_cdc_dev_desc, sizeof(k_cdc_dev_desc) };
static USB_OneDescriptor g_cdc_cfg_one = { (uint8_t *)k_cdc_cfg_desc, sizeof(k_cdc_cfg_desc) };
static USB_OneDescriptor g_hid_dev_one = { (uint8_t *)k_hid_dev_desc, sizeof(k_hid_dev_desc) };
static USB_OneDescriptor g_hid_cfg_one = { (uint8_t *)k_hid_cfg_desc, sizeof(k_hid_cfg_desc) };
static USB_OneDescriptor g_hid_class_one = { (uint8_t *)&k_hid_cfg_desc[18], 9 };
static USB_OneDescriptor g_hid_rep_one = { (uint8_t *)k_hid_report_desc, sizeof(k_hid_report_desc) };
static USB_OneDescriptor g_str_cdc[4] = {
    { (uint8_t *)k_str_lang, sizeof(k_str_lang) },
    { (uint8_t *)k_str_vendor, sizeof(k_str_vendor) },
    { (uint8_t *)k_str_prod_cdc, sizeof(k_str_prod_cdc) },
    { g_str_serial, sizeof(g_str_serial) },
};
static USB_OneDescriptor g_str_hid[4] = {
    { (uint8_t *)k_str_lang, sizeof(k_str_lang) },
    { (uint8_t *)k_str_vendor, sizeof(k_str_vendor) },
    { (uint8_t *)k_str_prod_hid, sizeof(k_str_prod_hid) },
    { g_str_serial, sizeof(g_str_serial) },
};

static void usb_fill_serial_from_uid(void)
{
    static const char hex[] = "0123456789ABCDEF";
    const volatile uint8_t *uid = (const volatile uint8_t *)(uintptr_t)N32_UID_ADDR;
    g_str_serial[0] = sizeof(g_str_serial);
    g_str_serial[1] = 0x03U;
    for (uint32_t i = 0; i < 12U; i++) {
        uint8_t b = uid[i];
        g_str_serial[2U + i * 4U] = (uint8_t)hex[b >> 4];
        g_str_serial[3U + i * 4U] = 0U;
        g_str_serial[4U + i * 4U] = (uint8_t)hex[b & 0x0FU];
        g_str_serial[5U + i * 4U] = 0U;
    }
}

/* Starts the next CDC IN packet from g_vcp_tx_ring; caller masks USB IRQ or is in ISR. */
static void usb_vcp_tx_kick_locked(void)
{
    if (g_usb_mode != LTX_USB_MODE_VCP || g_dev_state != USB_STATE_CONFIGURED || g_vcp_tx_busy) {
        return;
    }

    uint16_t head = g_vcp_tx_head;
    uint16_t tail = g_vcp_tx_tail;
    if (head == tail) {
        if (g_vcp_need_zlp) {
            g_vcp_need_zlp = false;
            g_vcp_tx_busy = true;
            USB_SetEpTxCnt(ENDP1, 0);
            USB_SetEpTxValid(ENDP1);
        }
        return;
    }

    uint8_t pkt[N32_USB_VCP_PKT_SZ];
    uint16_t len = 0;
    while (tail != head && len < N32_USB_VCP_PKT_SZ) {
        pkt[len++] = g_vcp_tx_ring[tail];
        tail = (uint16_t)((tail + 1U) % N32_USB_VCP_TX_SZ);
    }
    g_vcp_tx_tail = tail;
    /* Exact full packet with empty ring needs a follow-up ZLP so hosts flush immediately */
    g_vcp_need_zlp = (len == N32_USB_VCP_PKT_SZ && tail == head);
    g_vcp_tx_busy = true;

    USB_CopyUserToPMABuf(pkt, ENDP1_TXADDR, len);
    USB_SetEpTxCnt(ENDP1, len);
    USB_SetEpTxValid(ENDP1);
}

static void usb_ep1_in_cb(void)
{
    if (g_usb_mode == LTX_USB_MODE_VCP) {
        g_vcp_tx_busy = false;
        usb_vcp_tx_kick_locked();
    } else if (g_usb_mode == LTX_USB_MODE_HID) {
        g_hid_tx_busy = false;
    }
}

static uint16_t usb_vcp_rx_free(void)
{
    uint16_t used = (uint16_t)((g_vcp_rx_head - g_vcp_rx_tail) & (N32_USB_VCP_RX_SZ - 1U));
    return (uint16_t)((N32_USB_VCP_RX_SZ - 1U) - used);
}

static void usb_ep3_out_cb(void)
{
    if (g_usb_mode != LTX_USB_MODE_VCP) return;
    uint8_t buf[N32_USB_VCP_PKT_SZ];
    uint32_t cnt = USB_SilRead(EP3_OUT, buf);
    if (cnt > N32_USB_VCP_PKT_SZ) cnt = N32_USB_VCP_PKT_SZ;
    for (uint32_t i = 0; i < cnt; i++) {
        uint16_t next = (uint16_t)((g_vcp_rx_head + 1U) & (N32_USB_VCP_RX_SZ - 1U));
        if (next == g_vcp_rx_tail) break;
        g_vcp_rx_ring[g_vcp_rx_head] = buf[i];
        g_vcp_rx_head = next;
    }
    /* Hold EP3 in hardware NAK when less than one full packet fits so bulk hosts back off */
    if (usb_vcp_rx_free() >= N32_USB_VCP_PKT_SZ) {
        g_vcp_rx_paused = false;
        USB_SetEpRxValid(ENDP3);
    } else {
        g_vcp_rx_paused = true;
    }
}

void (*pEpInt_IN[7])(void) = {
    usb_ep1_in_cb, USB_ProcessNop, USB_ProcessNop, USB_ProcessNop, USB_ProcessNop, USB_ProcessNop, USB_ProcessNop,
};

void (*pEpInt_OUT[7])(void) = {
    USB_ProcessNop, USB_ProcessNop, usb_ep3_out_cb, USB_ProcessNop, USB_ProcessNop, USB_ProcessNop, USB_ProcessNop,
};

static void usb_prop_init(void)
{
    pInformation->CurrentConfiguration = 0;
    _SetCNTR(CTRL_FRST);
    wInterrupt_Mask = 0;
    _SetCNTR(wInterrupt_Mask);
    _SetISTR(0);
    USB_SilInit();
    g_dev_state = USB_STATE_UNCONNECTED;
}

static void usb_prop_reset(void)
{
    pInformation->CurrentConfiguration = 0;
    pInformation->CurrentInterface = 0;
    pInformation->CurrentFeature = (g_usb_mode == LTX_USB_MODE_HID) ? k_hid_cfg_desc[7] : k_cdc_cfg_desc[7];

    g_vcp_tx_busy = false;
    g_vcp_need_zlp = false;
    g_vcp_rx_paused = false;
    g_hid_tx_busy = false;

    USB_SetBuftab(BTABLE_ADDRESS);

    /* EP0 control */
    USB_SetEpType(ENDP0, EP_CONTROL);
    SetEPTxStatus(ENDP0, EP_TX_STALL);
    USB_SetEpRxAddr(ENDP0, ENDP0_RXADDR);
    USB_SetEpTxAddr(ENDP0, ENDP0_TXADDR);
    USB_ClrStsOut(ENDP0);
    USB_SetEpRxCnt(ENDP0, Device_Property.MaxPacketSize);
    USB_SetEpRxValid(ENDP0);

    if (g_usb_mode == LTX_USB_MODE_HID) {
        USB_SetEpType(ENDP1, EP_INTERRUPT);
        USB_SetEpTxAddr(ENDP1, ENDP1_TXADDR);
        USB_SetEpTxCnt(ENDP1, N32_USB_HID_REPORT_SZ);
        SetEPRxStatus(ENDP1, EP_RX_DIS);
        SetEPTxStatus(ENDP1, EP_TX_NAK);
    } else {
        /* EP1 bulk IN */
        USB_SetEpType(ENDP1, EP_BULK);
        USB_SetEpTxAddr(ENDP1, ENDP1_TXADDR);
        SetEPTxStatus(ENDP1, EP_TX_NAK);
        SetEPRxStatus(ENDP1, EP_RX_DIS);
        /* EP2 interrupt IN (ACM notifications) */
        USB_SetEpType(ENDP2, EP_INTERRUPT);
        USB_SetEpTxAddr(ENDP2, ENDP2_TXADDR);
        SetEPRxStatus(ENDP2, EP_RX_DIS);
        SetEPTxStatus(ENDP2, EP_TX_NAK);
        /* EP3 bulk OUT */
        USB_SetEpType(ENDP3, EP_BULK);
        USB_SetEpRxAddr(ENDP3, ENDP3_RXADDR);
        USB_SetEpRxCnt(ENDP3, N32_USB_VCP_PKT_SZ);
        SetEPRxStatus(ENDP3, EP_RX_VALID);
        SetEPTxStatus(ENDP3, EP_TX_DIS);
    }

    USB_SetDeviceAddress(0);
    _SetCNTR(wInterrupt_Mask);
    g_dev_state = USB_STATE_ATTACHED;
}

static void usb_prop_status_in(void)
{
    if (g_cdc_req == CDC_SET_LINE_CODING) {
        g_cdc_req = 0;
    }
}

static void usb_prop_status_out(void)
{
}

static uint8_t *usb_cdc_line_coding_copy(uint16_t length)
{
    if (length == 0U) {
        pInformation->Ctrl_Info.Usb_wLength = sizeof(g_line_coding);
        return NULL;
    }
    return (uint8_t *)&g_line_coding;
}

static uint8_t *usb_hid_get_report_desc(uint16_t length)
{
    return Standard_GetDescriptorData(length, &g_hid_rep_one);
}

static uint8_t *usb_hid_get_class_desc(uint16_t length)
{
    return Standard_GetDescriptorData(length, &g_hid_class_one);
}

static uint8_t *usb_hid_get_protocol(uint16_t length)
{
    if (length == 0U) {
        pInformation->Ctrl_Info.Usb_wLength = 1U;
        return NULL;
    }
    return (uint8_t *)&g_hid_protocol;
}

static USB_Result usb_prop_data_setup(uint8_t req)
{
    uint8_t *(*copy_fn)(uint16_t) = NULL;

    if (g_usb_mode == LTX_USB_MODE_HID) {
        if (req == GET_DESCRIPTOR && Type_Recipient == (STANDARD_REQUEST | INTERFACE_RECIPIENT) &&
            pInformation->USBwIndex0 == 0U) {
            if (pInformation->USBwValue1 == HID_REPORT_DESC_TYPE) {
                copy_fn = usb_hid_get_report_desc;
            } else if (pInformation->USBwValue1 == HID_DESC_TYPE) {
                copy_fn = usb_hid_get_class_desc;
            }
        } else if (Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT) && req == HID_GET_PROTOCOL) {
            copy_fn = usb_hid_get_protocol;
        }
    } else if (g_usb_mode == LTX_USB_MODE_VCP) {
        if (Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT)) {
            if (req == CDC_GET_LINE_CODING) {
                copy_fn = usb_cdc_line_coding_copy;
            } else if (req == CDC_SET_LINE_CODING) {
                copy_fn = usb_cdc_line_coding_copy;
                g_cdc_req = CDC_SET_LINE_CODING;
            }
        }
    }

    if (copy_fn == NULL) return UnSupport;
    pInformation->Ctrl_Info.CopyData = copy_fn;
    pInformation->Ctrl_Info.Usb_wOffset = 0;
    (*copy_fn)(0);
    return Success;
}

static USB_Result usb_prop_nodata_setup(uint8_t req)
{
    if (Type_Recipient != (CLASS_REQUEST | INTERFACE_RECIPIENT)) return UnSupport;
    if (g_usb_mode == LTX_USB_MODE_HID) {
        if (req == HID_SET_PROTOCOL) {
            g_hid_protocol = pInformation->USBwValue0;
            return Success;
        }
    } else if (g_usb_mode == LTX_USB_MODE_VCP) {
        if (req == CDC_SET_COMM_FEATURE || req == CDC_SET_CONTROL_LINE_STATE) {
            return Success;
        }
    }
    return UnSupport;
}

static USB_Result usb_prop_get_iface_setting(uint8_t iface, uint8_t alt)
{
    if (alt > 0U) return UnSupport;
    if (g_usb_mode == LTX_USB_MODE_HID) return (iface == 0U) ? Success : UnSupport;
    return (iface <= 1U) ? Success : UnSupport;
}

static uint8_t *usb_prop_get_dev_desc(uint16_t length)
{
    return Standard_GetDescriptorData(length, (g_usb_mode == LTX_USB_MODE_HID) ? &g_hid_dev_one : &g_cdc_dev_one);
}

static uint8_t *usb_prop_get_cfg_desc(uint16_t length)
{
    return Standard_GetDescriptorData(length, (g_usb_mode == LTX_USB_MODE_HID) ? &g_hid_cfg_one : &g_cdc_cfg_one);
}

static uint8_t *usb_prop_get_str_desc(uint16_t length)
{
    uint8_t idx = pInformation->USBwValue0;
    if (idx >= 4U) return NULL;
    USB_OneDescriptor *tbl = (g_usb_mode == LTX_USB_MODE_HID) ? g_str_hid : g_str_cdc;
    return Standard_GetDescriptorData(length, &tbl[idx]);
}

static void usb_user_set_config(void)
{
    if (Device_Info.CurrentConfiguration != 0U) {
        g_dev_state = USB_STATE_CONFIGURED;
    }
}

static void usb_user_set_address(void)
{
    g_dev_state = USB_STATE_ADDRESSED;
}

DEVICE_PROP Device_Property = {
    usb_prop_init,
    usb_prop_reset,
    usb_prop_status_in,
    usb_prop_status_out,
    usb_prop_data_setup,
    usb_prop_nodata_setup,
    usb_prop_get_iface_setting,
    usb_prop_get_dev_desc,
    usb_prop_get_cfg_desc,
    usb_prop_get_str_desc,
    0,
    0x40,
};

USER_STANDARD_REQUESTS User_Standard_Requests = {
    USB_ProcessNop, usb_user_set_config, USB_ProcessNop, USB_ProcessNop,       USB_ProcessNop,
    USB_ProcessNop, USB_ProcessNop,      USB_ProcessNop, usb_user_set_address,
};

static void usb_hw_off(void)
{
    NVIC_DisableIRQ(USB_LP_IRQn);
    NVIC_DisableIRQ(USBWakeUp_IRQn);
    _DisPortPullup();
    _SetCNTR(CTRL_FRST);
    _SetISTR(0);
    _SetCNTR(CTRL_FRST | CTRL_PD);
    EXTI_ClrITPendBit(EXTI_LINE17);
    NVIC_ClearPendingIRQ(USB_LP_IRQn);
    NVIC_ClearPendingIRQ(USBWakeUp_IRQn);
    g_dev_state = USB_STATE_UNCONNECTED;
    g_vcp_tx_busy = false;
    g_vcp_need_zlp = false;
    g_vcp_rx_paused = false;
    g_hid_tx_busy = false;
    g_vcp_rx_head = 0;
    g_vcp_rx_tail = 0;
    g_vcp_tx_head = 0;
    g_vcp_tx_tail = 0;
}

static void usb_hw_on(void)
{
    NVIC_InitType nvic;
    EXTI_InitType exti;

    NVIC_DisableIRQ(USB_LP_IRQn);
    NVIC_DisableIRQ(USBWakeUp_IRQn);

    /* 96 MHz PLL / 2 = 48 MHz USB clock */
    RCC_ConfigUsbClk(RCC_USBCLK_SRC_PLLCLK_DIV2);
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_USB, ENABLE);
    RCC_EnableAPB1PeriphReset(RCC_APB1_PERIPH_USB, ENABLE);
    RCC_EnableAPB1PeriphReset(RCC_APB1_PERIPH_USB, DISABLE);

    EXTI_ClrITPendBit(EXTI_LINE17);
    NVIC_ClearPendingIRQ(USB_LP_IRQn);
    NVIC_ClearPendingIRQ(USBWakeUp_IRQn);

    /* Initialize USB library state (pInformation, pProperty) before enabling IRQs */
    usb_fill_serial_from_uid();
    _ClrDPCtrl();
    USB_Init();

    exti.EXTI_Line = EXTI_LINE17;
    exti.EXTI_Mode = EXTI_Mode_Interrupt;
    exti.EXTI_Trigger = EXTI_Trigger_Rising;
    exti.EXTI_LineCmd = ENABLE;
    EXTI_InitPeripheral(&exti);

    nvic.NVIC_IRQChannel = USB_LP_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 3;
    nvic.NVIC_IRQChannelSubPriority = 0;
    nvic.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&nvic);

    nvic.NVIC_IRQChannel = USBWakeUp_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 4;
    nvic.NVIC_IRQChannelSubPriority = 0;
    nvic.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&nvic);
}

void USB_LP_IRQHandler(void)
{
    wIstr = _GetISTR();
    if (pInformation == NULL || pProperty == NULL) {
        _SetISTR(0);
        return;
    }

    if ((wIstr & STS_CTRS & wInterrupt_Mask) != 0U) {
        USB_CorrectTransferLp();
    }
    if ((wIstr & STS_RST & wInterrupt_Mask) != 0U) {
        _SetISTR((uint16_t)CLR_RST);
        Device_Property.Reset();
    }
    if ((wIstr & STS_SOF & wInterrupt_Mask) != 0U) {
        _SetISTR((uint16_t)CLR_SOF);
        usb_vcp_tx_kick_locked();
    }
    if ((wIstr & STS_SUSPD & wInterrupt_Mask) != 0U) {
        /* Keep MCU awake for RF/mixer, only clear flag and record suspended state */
        uint16_t cntr = _GetCNTR();
        cntr |= CTRL_FSUSPD;
        _SetCNTR(cntr);
        _SetISTR((uint16_t)CLR_SUSPD);
        g_dev_state = USB_STATE_SUSPENDED;
    }
    if ((wIstr & STS_WKUP & wInterrupt_Mask) != 0U) {
        uint16_t cntr = _GetCNTR();
        cntr &= (uint16_t)(~CTRL_FSUSPD);
        _SetCNTR(cntr);
        _SetISTR((uint16_t)CLR_WKUP);
        g_dev_state = (Device_Info.CurrentConfiguration != 0U) ? USB_STATE_CONFIGURED : USB_STATE_ATTACHED;
    }
}

void USBWakeUp_IRQHandler(void)
{
    EXTI_ClrITPendBit(EXTI_LINE17);
}

void n32_usb_init_off(void)
{
    g_usb_mode = LTX_USB_MODE_OFF;
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_USB, ENABLE);
    usb_hw_off();
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_USB, DISABLE);
}

void n32_usb_set_mode(ltx_usb_mode_t mode)
{
    if (mode == g_usb_mode) return;

    if (g_usb_mode != LTX_USB_MODE_OFF) {
        usb_hw_off();
        if (mode != LTX_USB_MODE_OFF) {
            /* Brief D+ detach so the host re-enumerates the new personality */
            n32_delay_ms(N32_USB_DISCONNECT_MS);
        }
    }

    g_usb_mode = mode;
    if (mode != LTX_USB_MODE_OFF) {
        usb_hw_on();
    }
}

void n32_usb_hid_send_report(uint8_t buttons_mask, const uint16_t ch_us[8])
{
    if (g_usb_mode != LTX_USB_MODE_HID || g_dev_state != USB_STATE_CONFIGURED || g_hid_tx_busy) {
        return;
    }

    uint8_t report[N32_USB_HID_REPORT_SZ];
    report[0] = buttons_mask;
    for (int i = 0; i < 8; i++) {
        report[1 + i * 2] = (uint8_t)(ch_us[i] & 0xFFU);
        report[2 + i * 2] = (uint8_t)((ch_us[i] >> 8) & 0xFFU);
    }

    NVIC_DisableIRQ(USB_LP_IRQn);
    if (!g_hid_tx_busy && g_dev_state == USB_STATE_CONFIGURED) {
        g_hid_tx_busy = true;
        USB_SilWrite(EP1_IN, report, N32_USB_HID_REPORT_SZ);
        USB_SetEpTxValid(ENDP1);
    }
    NVIC_EnableIRQ(USB_LP_IRQn);
}

void n32_usb_vcp_send(const uint8_t *data, uint16_t len)
{
    if (g_usb_mode != LTX_USB_MODE_VCP || data == NULL || len == 0U) return;

    NVIC_DisableIRQ(USB_LP_IRQn);
    for (uint16_t i = 0; i < len; i++) {
        uint16_t next = (uint16_t)((g_vcp_tx_head + 1U) % N32_USB_VCP_TX_SZ);
        if (next == g_vcp_tx_tail) break;
        g_vcp_tx_ring[g_vcp_tx_head] = data[i];
        g_vcp_tx_head = next;
    }
    usb_vcp_tx_kick_locked();
    NVIC_EnableIRQ(USB_LP_IRQn);
}

uint16_t n32_usb_vcp_recv(uint8_t *buf, uint16_t max_len)
{
    uint16_t n = 0;
    while (g_vcp_rx_tail != g_vcp_rx_head && n < max_len) {
        buf[n++] = g_vcp_rx_ring[g_vcp_rx_tail];
        g_vcp_rx_tail = (uint16_t)((g_vcp_rx_tail + 1U) & (N32_USB_VCP_RX_SZ - 1U));
    }
    if (g_vcp_rx_paused) {
        NVIC_DisableIRQ(USB_LP_IRQn);
        if (g_vcp_rx_paused && g_usb_mode == LTX_USB_MODE_VCP && usb_vcp_rx_free() >= N32_USB_VCP_PKT_SZ) {
            g_vcp_rx_paused = false;
            USB_SetEpRxValid(ENDP3);
        }
        NVIC_EnableIRQ(USB_LP_IRQn);
    }
    return n;
}
