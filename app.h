/* SPDX-License-Identifier: MPL-2.0 */
/* SIEL Opera 6 emulation for M-VAVE FM-1 (built on fm1-base). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "OPERA-6"
#define APP_SPLASH_RGB RGB(56, 152, 245)   /* classic 1983 SIEL Opera 6 Italian blue */
#define APP_BLOCK 256u                     /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                          /* velocity and pressure from the keys (lib/touch.h) */
#define APP_BLE_AT_BOOT (!opera6_ble_off())
int opera6_ble_off(void);

/* Flash store objects (each owns an A/B pair of 4 KiB sectors, max 3840 bytes each):
 *   OBJ_SETTINGS : global config (octave, MIDI channel, vel curve, drift, last patch, ble_off)
 *   OBJ_PANEL    : FM-1 key velocity/pressure calibration (owned by fm1-base)
 *   OBJ_BLE      : own BLE stack address and pairing bonds
 *   OBJ_BANK_A   : Opera 6 user patches 00..47 (48 x 40 B + 16 B header = 1936 B)
 *   OBJ_BANK_B   : Opera 6 user patches 48..94 (47 x 40 B + 16 B header = 1896 B) */
enum {
    OBJ_SETTINGS,
    OBJ_PANEL,
    OBJ_BLE,
    OBJ_BANK_A,
    OBJ_BANK_B,
    OBJ_NOBJ
};
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u, 0xD8000u, 0xDA000u}

/* Companion service objects (backup/restore settings & 95-patch memory over USB SysEx) */
#define APP_FILE_OBJS { \
    {OBJ_SETTINGS, PLAT_FK_SETTINGS, PLAT_FF_READ | PLAT_FF_WRITE, "settings"}, \
    {OBJ_BANK_A,   PLAT_FK_BANK,     PLAT_FF_READ | PLAT_FF_WRITE, "bank_a"}, \
    {OBJ_BANK_B,   PLAT_FK_BANK,     PLAT_FF_READ | PLAT_FF_WRITE, "bank_b"} \
}
int app_file_busy(void);
void app_file_changed(uint32_t obj);

/* Platform contract callbacks */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* Host simulator test assertions */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
