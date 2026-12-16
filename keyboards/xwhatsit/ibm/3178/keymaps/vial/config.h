#pragma once

#define VIAL_KEYBOARD_UID {0x31, 0x78, 0xA4, 0x5C, 0x92, 0xE1, 0x0B, 0x4F}
#define DYNAMIC_KEYMAP_LAYER_COUNT 3

/* VIA forces BOOTMAGIC_ENABLE := lite, which compiles bootmagic_lite.c and
 * conflicts with CAPSENSE_CAL_ENABLED in matrix.c unless undefined here. */
#define BOOTMAGIC_LITE_ROW 0
#define BOOTMAGIC_LITE_COLUMN 0
#undef BOOTMAGIC_ENABLE
#undef BOOTMAGIC_LITE
