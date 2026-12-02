/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#ifndef LTX_MSP_IDS_H
#define LTX_MSP_IDS_H

#define MSP_API_VERSION 1
#define MSP_FC_VARIANT  2
#define MSP_FC_VERSION  3
#define MSP_BOARD_INFO  4
#define MSP_NAME        10
#define MSP_SET_NAME    11
#define MSP_SET_REBOOT  68
#define MSP_RC          105
#define MSP_ANALOG      110

/* LiteTX MSPv2 commands (0x4C00 .. 0x4C1F) */
#define MSP2_LTX_STATUS          0x4C01
#define MSP2_LTX_GET_GLOBAL      0x4C02
#define MSP2_LTX_SET_GLOBAL      0x4C03
#define MSP2_LTX_GET_MODEL       0x4C04 /* payload[0] = model idx, 0xFF or none = active */
#define MSP2_LTX_SET_MODEL       0x4C05
#define MSP2_LTX_GET_MODEL_LIST  0x4C06
#define MSP2_LTX_SELECT_MODEL    0x4C07
#define MSP2_LTX_RESET_MODEL     0x4C08
#define MSP2_LTX_CALIBRATE       0x4C09 /* see ltx_core_calibration() */
#define MSP2_LTX_ELRS_CMD        0x4C0A /* see ltx_elrs_command() */
#define MSP2_LTX_PASSTHROUGH     0x4C0B /* [enable], an optional second byte must be 0 */
#define MSP2_LTX_ENTER_DFU       0x4C0C
#define MSP2_LTX_ELRS_LUA_RELOAD 0x4C0D /* payload[0] = 0xEE or 0xEC */
#define MSP2_LTX_ELRS_LUA_READ   0x4C0E
#define MSP2_LTX_ELRS_LUA_WRITE  0x4C0F /* [target_addr, field_id, value] */
#define MSP2_LTX_SIM_CONTROL     0x4C10 /* handled by the virtual target only */
#define MSP2_LTX_SAVE_FLASH      0x4C11
#define MSP2_LTX_FINDER          0x4C12 /* [on], reply [on] */
#define MSP2_LTX_TELEMETRY       0x4C13 /* [clear?], reply ltx_telem_state_t */
#define MSP2_LTX_FORCE_RF        0x4C14 /* [on], RAM-only recovery override (resets on power-off) */

#endif /* LTX_MSP_IDS_H */
