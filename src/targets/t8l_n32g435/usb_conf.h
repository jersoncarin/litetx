/* USB-FS endpoint and PMA buffer layout for the N32G435 SDK driver. */

#ifndef USB_CONF_H
#define USB_CONF_H

#define EP_NUM (4)

/* Packet Memory Area (512 bytes total): BTABLE + EP0 + EP1/EP2/EP3 */
#define BTABLE_ADDRESS (0x00)
#define ENDP0_RXADDR   (0x40)
#define ENDP0_TXADDR   (0x80)
#define ENDP1_TXADDR   (0xC0)
#define ENDP2_TXADDR   (0x100)
#define ENDP3_RXADDR   (0x110)

#define IMR_MSK (CTRL_CTRSM | CTRL_RSTM | CTRL_SOFM | CTRL_SUSPDM | CTRL_WKUPM)

#define EP2_IN_Callback USB_ProcessNop
#define EP3_IN_Callback USB_ProcessNop
#define EP4_IN_Callback USB_ProcessNop
#define EP5_IN_Callback USB_ProcessNop
#define EP6_IN_Callback USB_ProcessNop
#define EP7_IN_Callback USB_ProcessNop

#define EP1_OUT_Callback USB_ProcessNop
#define EP2_OUT_Callback USB_ProcessNop
#define EP4_OUT_Callback USB_ProcessNop
#define EP5_OUT_Callback USB_ProcessNop
#define EP6_OUT_Callback USB_ProcessNop
#define EP7_OUT_Callback USB_ProcessNop

#endif /* USB_CONF_H */
