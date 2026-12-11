/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Seth Graves; built on fm1-base by Charles Vestal */
/* SUBMERGED for the FM-1: submerged dub techno after Porter Ricks and Basic Channel, played by riding its filter,
 * water, echo and pressure. This header is the app's half of the contract with the platform (device/unity.c,
 * host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "SUBMERGED"
#define APP_SPLASH_RGB RGB(127, 214, 207)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                        /* the keys' analog readings (lib/touch.h): light, quick presses count */

/* the store: the settings and the panel calibration (the platform's), and their flash offsets */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u}

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
#define APP_OVERLOAD                     /* the render near its limit: app_overload stops the bubbles */
void app_overload(void);

#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
