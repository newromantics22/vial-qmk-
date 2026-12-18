/* Copyright 2020 Purdea Andrei
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "quantum.h"
#include "raw_hid.h"
#include "util_comm.h"
#include "matrix_manipulate.h"
#include <string.h>
#include <tmk_core/common/eeprom.h>
#include <tmk_core/common/eeconfig.h>
#include <progmem.h>
#ifdef SOLENOID_ENABLE
#include "haptic.h"
#include "solenoid.h"
extern haptic_config_t haptic_config;
extern bool solenoid_on;

#define SOLENOID_PRESETS_MAGIC 0x3178

typedef union {
    uint32_t raw;
    struct {
        uint8_t magic;
        uint8_t key_mode;
        uint8_t special_mask;
        uint8_t special_dwell;
    };
} solenoid_ext_config_t;

static solenoid_ext_config_t solenoid_ext;
static bool solenoid_ext_loaded = false;
static uint16_t solenoid_presets[4] = { 15, 40, 160, 240 };
static bool solenoid_presets_loaded = false;
static bool sol_power_on = true;

#ifdef SOLENOID_SWITCH_PIN
static bool sw_initialized = false;
static bool sw_last_raw = true;
static bool sw_stable = true;
static uint16_t sw_change_time = 0;
#endif

static void solenoid_ext_ensure_loaded(void) {
    if (solenoid_ext_loaded) return;
    solenoid_ext.raw = eeconfig_read_user();
    if (solenoid_ext.magic != 0xA5 || solenoid_ext.key_mode > SOLENOID_KEY_MODE_ALWAYS_SPECIAL) {
        solenoid_ext.magic = 0xA5;
        solenoid_ext.key_mode = SOLENOID_KEY_MODE_ALL;
        solenoid_ext.special_mask = SOLENOID_SPEC_ENTER;
        solenoid_ext.special_dwell = 0;
        eeconfig_update_user(solenoid_ext.raw);
    }
    solenoid_ext_loaded = true;
}

static uint16_t clamp_preset_tenths(uint16_t v) {
    if (v < SOLENOID_MIN_DWELL_TENTHS) return SOLENOID_MIN_DWELL_TENTHS;
    if (v > SOLENOID_MAX_DWELL_TENTHS) return SOLENOID_MAX_DWELL_TENTHS;
    return v;
}

static void solenoid_presets_save(void) {
    uint32_t p01 = ((uint32_t)solenoid_presets[0]) | (((uint32_t)solenoid_presets[1]) << 16);
    uint32_t p23 = ((uint32_t)solenoid_presets[2]) | (((uint32_t)solenoid_presets[3]) << 16);
    eeprom_update_dword(EECONFIG_RGBLIGHT, p01);
    eeprom_update_dword(EECONFIG_LED_MATRIX, p23);
    eeprom_update_word(EECONFIG_LED_MATRIX_EXTENDED, SOLENOID_PRESETS_MAGIC);
}

static void solenoid_presets_ensure_loaded(void) {
    if (solenoid_presets_loaded) return;
    if (eeprom_read_word(EECONFIG_LED_MATRIX_EXTENDED) != SOLENOID_PRESETS_MAGIC) {
        solenoid_presets[0] = 15;
        solenoid_presets[1] = 40;
        solenoid_presets[2] = 160;
        solenoid_presets[3] = 240;
        solenoid_presets_save();
    } else {
        uint32_t p01 = eeprom_read_dword(EECONFIG_RGBLIGHT);
        uint32_t p23 = eeprom_read_dword(EECONFIG_LED_MATRIX);
        solenoid_presets[0] = clamp_preset_tenths((uint16_t)(p01 & 0xFFFF));
        solenoid_presets[1] = clamp_preset_tenths((uint16_t)((p01 >> 16) & 0xFFFF));
        solenoid_presets[2] = clamp_preset_tenths((uint16_t)(p23 & 0xFFFF));
        solenoid_presets[3] = clamp_preset_tenths((uint16_t)((p23 >> 16) & 0xFFFF));
    }
    solenoid_presets_loaded = true;
}

static void solenoid_ext_update_enable_pin(void) {
#ifdef USING_SOLENOID_ENABLE_PIN
    bool need_power = haptic_config.enable ||
                      (solenoid_ext.key_mode == SOLENOID_KEY_MODE_ALWAYS_SPECIAL &&
                       (solenoid_ext.special_mask & 0x3F) != 0);
    if (!need_power && solenoid_on) return;
    if (need_power != sol_power_on) {
        writePin(USING_SOLENOID_ENABLE_PIN, need_power ? 1 : 0);
        sol_power_on = need_power;
        if (need_power) {
            wait_ms(12);
        }
    }
#endif
}

void solenoid_ext_init(void) {
    solenoid_ext_ensure_loaded();
    solenoid_presets_ensure_loaded();
#ifdef SOLENOID_SWITCH_PIN
    setPinInputHigh(SOLENOID_SWITCH_PIN);
    wait_us(50);
    sw_last_raw = readPin(SOLENOID_SWITCH_PIN);
    sw_stable = sw_last_raw;
    sw_change_time = timer_read();
    sw_initialized = true;
#endif
    solenoid_ext_update_enable_pin();
}

void solenoid_ext_task(void) {
    solenoid_ext_ensure_loaded();
#ifdef SOLENOID_SWITCH_PIN
    if (sw_initialized) {
        bool raw = readPin(SOLENOID_SWITCH_PIN);
        if (raw != sw_last_raw) {
            sw_last_raw = raw;
            sw_change_time = timer_read();
        } else if (raw != sw_stable && timer_elapsed(sw_change_time) >= 25) {
            sw_stable = raw;
            bool invert = (solenoid_ext.special_mask & SOLENOID_FLAG_INVERT_SW) != 0;
            bool want_on = invert ? sw_stable : !sw_stable;
            if (want_on) {
                haptic_enable();
                solenoid_ext_update_enable_pin();
                solenoid_fire_tenths(haptic_get_dwell_tenths());
            } else {
                haptic_disable();
            }
        }
    }
#endif
    solenoid_ext_update_enable_pin();
}

void solenoid_ext_apply_preset(uint8_t slot) {
    if (slot >= 4) return;
    solenoid_ext_ensure_loaded();
    solenoid_presets_ensure_loaded();
    uint16_t dt = solenoid_presets[slot];
    haptic_set_dwell_tenths(dt);
    haptic_enable();
    solenoid_ext_update_enable_pin();
    solenoid_fire_tenths(dt);
}

static bool is_special_solenoid_key(uint16_t keycode, keyrecord_t *record, uint8_t mask) {
    uint16_t kc = keycode;
    if (((keycode >= QK_MOD_TAP && keycode <= QK_MOD_TAP_MAX) ||
         (keycode >= QK_LAYER_TAP && keycode <= QK_LAYER_TAP_MAX)) &&
        record->tap.count > 0) {
        kc = keycode & 0xFF;
    }
    if ((mask & SOLENOID_SPEC_ENTER) && (kc == KC_ENT || kc == KC_PENT)) return true;
    if ((mask & SOLENOID_SPEC_SPACE) && (kc == KC_SPC)) return true;
    if ((mask & SOLENOID_SPEC_BKSP) && (kc == KC_BSPC || kc == KC_DEL)) return true;
    if ((mask & SOLENOID_SPEC_TAB) && (kc == KC_TAB)) return true;
    if ((mask & SOLENOID_SPEC_ESC) && (kc == KC_ESC)) return true;
    if ((mask & SOLENOID_SPEC_MODS) && IS_MOD(keycode)) return true;
    return false;
}

static uint16_t solenoid_ext_get_special_dwell_tenths(void) {
    uint8_t frac = (haptic_config.amplitude >> 4) & 0x0F;
    if (frac > 9) frac = 0;
    uint16_t dt = (uint16_t)solenoid_ext.special_dwell * 10 + frac;
    return (dt >= SOLENOID_MIN_DWELL_TENTHS) ? dt : 0;
}

static void solenoid_ext_set_special_dwell_tenths(uint16_t dt) {
    if (dt == 0) {
        solenoid_ext.special_dwell = 0;
        haptic_config.amplitude &= 0x0F;
    } else {
        if (dt < SOLENOID_MIN_DWELL_TENTHS) dt = SOLENOID_MIN_DWELL_TENTHS;
        if (dt > SOLENOID_MAX_DWELL_TENTHS) dt = SOLENOID_MAX_DWELL_TENTHS;
        solenoid_ext.special_dwell = (uint8_t)(dt / 10);
        haptic_config.amplitude = (haptic_config.amplitude & 0x0F) | (((uint8_t)(dt % 10) & 0x0F) << 4);
    }
    eeconfig_update_haptic(haptic_config.raw);
    eeconfig_update_user(solenoid_ext.raw);
}

bool process_haptic_kb(uint16_t keycode, keyrecord_t *record) {
    solenoid_ext_ensure_loaded();
    bool is_special = is_special_solenoid_key(keycode, record, solenoid_ext.special_mask & 0x3F);
    bool allow_fire = false;
    switch (solenoid_ext.key_mode) {
        case SOLENOID_KEY_MODE_SPECIAL_ONLY:
            allow_fire = haptic_config.enable && is_special;
            break;
        case SOLENOID_KEY_MODE_ALWAYS_SPECIAL:
            allow_fire = is_special || haptic_config.enable;
            break;
        case SOLENOID_KEY_MODE_ALL:
        default:
            allow_fire = haptic_config.enable;
            break;
    }
    if (allow_fire) {
        bool trigger = record->event.pressed ? (haptic_config.feedback < 2) : (haptic_config.feedback > 0);
        if (trigger) {
            uint16_t spec_t  = solenoid_ext_get_special_dwell_tenths();
            uint16_t dwell_t = (is_special && spec_t >= SOLENOID_MIN_DWELL_TENTHS)
                                   ? spec_t
                                   : haptic_get_dwell_tenths();
            solenoid_fire_tenths(dwell_t);
        }
    }
    return false;
}

uint8_t solenoid_ext_cycle_mode(void) {
    solenoid_ext_ensure_loaded();
    solenoid_ext.key_mode = (solenoid_ext.key_mode + 1) % 3;
    eeconfig_update_user(solenoid_ext.raw);
    solenoid_fire_tenths(haptic_get_dwell_tenths());
    return solenoid_ext.key_mode;
}
#endif

#if defined(KEYBOARD_SHARED_EP) && defined(RAW_ENABLE)
#error "Enabling the KEYBOARD_SHARED_EP will make the util be unable to communicate with the firmware, because due to hidapi limiations, the util can't figure out which interface to talk to, so it hardcodes interface zero."
#endif

#ifndef RAW_EPSIZE
#define RAW_EPSIZE 32
#endif

#define min(x, y) (((x) < (y))?(x):(y))

extern const char PROGMEM KEYBOARD_FILENAME[]; // This must be defined in keyboard_name.c to equal the filename. This is sent back to the PC-side software for it to determine which keyboard we are using.

static const uint8_t magic[] = UTIL_COMM_MAGIC;

#ifdef VIA_ENABLE
void raw_hid_receive_kb(uint8_t *data, uint8_t length) {
#else
void raw_hid_receive(uint8_t *data, uint8_t length) {
#endif
    if (0 != memcmp(data, magic, sizeof(magic))) {
        return;
    }
    uint8_t response[RAW_EPSIZE];
    memset(response, 0, sizeof(response));
    memcpy(response, magic, sizeof(magic));
    response[2] = UTIL_COMM_RESPONSE_ERROR;
    switch (data[2])
    {
        case UTIL_COMM_GET_VERSION:
            response[2] = UTIL_COMM_RESPONSE_OK;
            response[3] = UTIL_COMM_VERSION_MAJOR;
            response[4] = UTIL_COMM_VERSION_MID;
            response[5] = (UTIL_COMM_VERSION_MINOR >> 8) & 0xff;
            response[6] = (UTIL_COMM_VERSION_MINOR >> 0) & 0xff;
            break;
        case UTIL_COMM_DISABLE_KEYBOARD:
            response[2] = UTIL_COMM_RESPONSE_OK;
            response[3] = (uint8_t) keyboard_scan_enabled;
            keyboard_scan_enabled = 0;
            break;
        case UTIL_COMM_ENABLE_KEYBOARD:
            response[2] = UTIL_COMM_RESPONSE_OK;
            response[3] = (uint8_t) keyboard_scan_enabled;
            keyboard_scan_enabled = 1;
            break;
        case UTIL_COMM_ENTER_BOOTLOADER:
            keyboard_scan_enabled = 0;
            wait_ms(10);
            bootloader_jump();
            // we should not be reaching the following:
            wait_ms(10);
            response[2] = UTIL_COMM_RESPONSE_OK;
            break;
        case UTIL_COMM_GET_KEYSTATE:
            response[2] = UTIL_COMM_RESPONSE_OK;
            {
                matrix_row_t current_matrix[MATRIX_ROWS];
                matrix_scan_raw(current_matrix);
                char *current_matrix_ptr = (char *)current_matrix;
                int offset = 0;
                if (sizeof(current_matrix) > 32-3)
                {
                    offset = data[3];
                    current_matrix_ptr += offset;
                }
                memcpy(&response[3], current_matrix_ptr, min(32-3, sizeof(current_matrix)-offset));
            }
            break;
        case UTIL_COMM_GET_THRESHOLDS:
            response[2] = UTIL_COMM_RESPONSE_OK;
            #if CAPSENSE_CAL_ENABLED
            response[3] = CAPSENSE_CAL_BINS;
            {
                const uint8_t cal_bin = data[3];
                response[4] = cal_thresholds[cal_bin] & 0xff;
                response[5] = (cal_thresholds[cal_bin] >> 8) & 0xff;
                char *assigned_to_threshold_ptr = (char *)assigned_to_threshold[cal_bin];
                int offset = 0;
                if (sizeof(assigned_to_threshold[cal_bin]) > 32-6)
                {
                    offset = data[4];
                    assigned_to_threshold_ptr += offset;
                }
                memcpy(&response[6], assigned_to_threshold_ptr, min(32-6, sizeof(assigned_to_threshold[cal_bin]) - offset));
            }
            #else
            response[3] = 0;
            response[4] = (CAPSENSE_HARDCODED_THRESHOLD) & 0xff;
            response[5] = ((CAPSENSE_HARDCODED_THRESHOLD) >> 8) & 0xff;
            #endif
            break;
        case UTIL_COMM_GET_KEYBOARD_FILENAME:
            {
                int string_length = strlen_P(KEYBOARD_FILENAME) + 1;
                const uint8_t offset = data[3];
                response[2] = UTIL_COMM_RESPONSE_OK;
                if (offset >= string_length) {
                    response[3] = 0;
                } else {
                    const char *substring = KEYBOARD_FILENAME + offset;
                    string_length -= offset;
                    if (string_length > RAW_EPSIZE - 3) {
                        string_length = RAW_EPSIZE - 3;
                    }
                    memcpy_P(&response[3], substring, string_length);
                }
                break;
            }
        case UTIL_COMM_ERASE_EEPROM:
            {
                response[2] = UTIL_COMM_RESPONSE_OK;
                uint16_t addr;
                for (addr=0; addr<E2END; addr += 1)
                {
                    eeprom_update_byte((uint8_t*)addr, 0xff);
                }
                break;
            }
        case UTIL_COMM_GET_SIGNAL_VALUE:
            {
                response[2] = UTIL_COMM_RESPONSE_OK;
                uint8_t col = data[3];
                uint8_t row = data[4];
                uint8_t count = data[5];
                int i;
                for (i=0;i<count;i++)
                {
                    uint16_t value = measure_middle_keymap_coords(col, row, CAPSENSE_HARDCODED_SAMPLE_TIME, 8);
                    response[3+i*2] = value & 0xff;
                    response[3+i*2+1] = (value >> 8) & 0xff;
                    col += 1;
                    if (col >= MATRIX_COLS) {
                        col -= MATRIX_COLS;
                        row += 1;
                    }
                    if (row >= MATRIX_CAPSENSE_ROWS)
                    {
                        break;
                    }
                }
                break;
            }
        case UTIL_COMM_GET_KEYBOARD_DETAILS:
            {
                response[2] = UTIL_COMM_RESPONSE_OK;
                response[3] = MATRIX_COLS;
                response[4] = MATRIX_ROWS;
                #if defined(CONTROLLER_IS_XWHATSIT_BEAMSPRING_REV_4)
                response[5] = 1;
                #elif defined(CONTROLLER_IS_XWHATSIT_MODEL_F_OR_WCASS_MODEL_F)
                response[5] = 2;
                #elif defined(CONTROLLER_IS_THROUGH_HOLE_BEAMSPRING)
                response[5] = 3;
                #elif defined(CONTROLLER_IS_THROUGH_HOLE_MODEL_F)
                response[5] = 4;
                #else
                response[5] = 0;
                #endif
                response[6] = CAPSENSE_KEYBOARD_SETTLE_TIME_US;
                response[7] = CAPSENSE_DAC_SETTLE_TIME_US;
                response[8] = CAPSENSE_HARDCODED_SAMPLE_TIME;
                response[9] = CAPSENSE_CAL_ENABLED;
                response[10] = CAPSENSE_DAC_MAX & 0xFF;
                response[11] = (CAPSENSE_DAC_MAX >> 8) & 0xFF;
                response[12] = MATRIX_CAPSENSE_ROWS;
                response[13] = 0; // reserved for future
                response[14] = 0; // reserved for future
                response[15] = 0; // reserved for future
                break;
            }
        case UTIL_COMM_SHIFT_DATA:
        case UTIL_COMM_SHIFT_DATA_EXT:
            {
                response[2] = UTIL_COMM_RESPONSE_OK;
                uint32_t shdata = (((uint32_t)(data[3])) << 0) |
                                (((uint32_t)(data[4])) << 8) |
                                (((uint32_t)(data[5])) << 16) |
                                (((uint32_t)(data[6])) << 24);
                int data_idle = 0;
                int shcp_idle = 0;
                int stcp_idle = 0;
                if (data[2] == UTIL_COMM_SHIFT_DATA_EXT)
                {
                    data_idle = data[7];
                    shcp_idle = data[8];
                    stcp_idle = data[9];
                }
                shift_data(shdata, data_idle, shcp_idle, stcp_idle);
                response[3] = readPin(CAPSENSE_SHIFT_DIN);
                response[4] = readPin(CAPSENSE_SHIFT_SHCP);
                response[5] = readPin(CAPSENSE_SHIFT_STCP);
                break;
            }
        case UTIL_COMM_SET_DAC_VALUE:
            {
                response[2] = UTIL_COMM_RESPONSE_OK;
                uint16_t value = data[3] | (((uint16_t)data[4]) << 8);
                dac_write_threshold(value);
                break;
            }
        case UTIL_COMM_GET_ROW_STATE:
            {
                response[2] = UTIL_COMM_RESPONSE_OK;
                response[3] = test_single(255, 0, NULL);
                break;
            }
        case UTIL_COMM_GET_SOLENOID:
            #ifdef SOLENOID_ENABLE
            solenoid_ext_ensure_loaded();
            {
                uint16_t dt = haptic_get_dwell_tenths();
                uint16_t st = solenoid_ext_get_special_dwell_tenths();
                response[2]  = UTIL_COMM_RESPONSE_OK;
                response[3]  = haptic_config.enable ? 1 : 0;
                response[4]  = haptic_config.dwell;
                response[5]  = SOLENOID_MIN_DWELL;
                response[6]  = SOLENOID_MAX_DWELL;
                response[7]  = haptic_config.feedback;
                response[8]  = haptic_config.buzz ? 1 : 0;
                response[9]  = solenoid_ext.key_mode;
                response[10] = solenoid_ext.special_mask & 0x3F;
                response[11] = solenoid_ext.special_dwell;
                response[12] = 2;
                response[13] = dt & 0xFF;
                response[14] = (dt >> 8) & 0xFF;
                response[15] = st & 0xFF;
                response[16] = (st >> 8) & 0xFF;
                response[17] = SOLENOID_MIN_DWELL_TENTHS;
                response[18] = (solenoid_ext.special_mask & SOLENOID_FLAG_INVERT_SW) ? 1 : 0;
                #ifdef SOLENOID_SWITCH_PIN
                response[19] = readPin(SOLENOID_SWITCH_PIN) ? 0 : 1;
                #else
                response[19] = 0xFF;
                #endif
            }
            #endif
            break;
        case UTIL_COMM_SET_SOLENOID:
            #ifdef SOLENOID_ENABLE
            {
                solenoid_ext_ensure_loaded();
                if (data[3] <= 1) {
                    if (data[3]) {
                        haptic_enable();
                    } else {
                        haptic_disable();
                    }
                }
                if (data[10] == 2) {
                    uint16_t dt = data[11] | ((uint16_t)data[12] << 8);
                    if (dt != 0xFFFF) {
                        haptic_set_dwell_tenths(dt);
                    }
                    uint16_t st = data[13] | ((uint16_t)data[14] << 8);
                    if (st != 0xFFFF) {
                        solenoid_ext_set_special_dwell_tenths(st);
                    }
                } else {
                    if (data[4] != 0xFF) {
                        uint8_t dwell = data[4];
                        if (dwell < SOLENOID_MIN_DWELL) dwell = SOLENOID_MIN_DWELL;
                        if (dwell > SOLENOID_MAX_DWELL) dwell = SOLENOID_MAX_DWELL;
                        haptic_set_dwell_tenths((uint16_t)dwell * 10);
                    }
                    if (data[9] != 0xFF) {
                        uint8_t sd = data[9];
                        if (sd != 0) {
                            if (sd < SOLENOID_MIN_DWELL) sd = SOLENOID_MIN_DWELL;
                            if (sd > SOLENOID_MAX_DWELL) sd = SOLENOID_MAX_DWELL;
                        }
                        solenoid_ext_set_special_dwell_tenths((uint16_t)sd * 10);
                    }
                }
                if (data[5] < HAPTIC_FEEDBACK_MAX) {
                    haptic_set_feedback(data[5]);
                }
                if (data[6] <= 1) {
                    haptic_set_buzz(data[6]);
                }
                if (data[7] <= SOLENOID_KEY_MODE_ALWAYS_SPECIAL) {
                    solenoid_ext.key_mode = data[7];
                }
                if (data[8] != 0xFF) {
                    solenoid_ext.special_mask = (solenoid_ext.special_mask & SOLENOID_FLAG_INVERT_SW) | (data[8] & 0x3F);
                }
                if (data[10] == 2 && data[15] <= 1) {
                    if (data[15]) {
                        solenoid_ext.special_mask |= SOLENOID_FLAG_INVERT_SW;
                    } else {
                        solenoid_ext.special_mask &= ~SOLENOID_FLAG_INVERT_SW;
                    }
                }
                eeconfig_update_user(solenoid_ext.raw);
                solenoid_ext_update_enable_pin();
                {
                    uint16_t dt = haptic_get_dwell_tenths();
                    uint16_t st = solenoid_ext_get_special_dwell_tenths();
                    response[2]  = UTIL_COMM_RESPONSE_OK;
                    response[3]  = haptic_config.enable ? 1 : 0;
                    response[4]  = haptic_config.dwell;
                    response[5]  = SOLENOID_MIN_DWELL;
                    response[6]  = SOLENOID_MAX_DWELL;
                    response[7]  = haptic_config.feedback;
                    response[8]  = haptic_config.buzz ? 1 : 0;
                    response[9]  = solenoid_ext.key_mode;
                    response[10] = solenoid_ext.special_mask & 0x3F;
                    response[11] = solenoid_ext.special_dwell;
                    response[12] = 2;
                    response[13] = dt & 0xFF;
                    response[14] = (dt >> 8) & 0xFF;
                    response[15] = st & 0xFF;
                    response[16] = (st >> 8) & 0xFF;
                    response[17] = SOLENOID_MIN_DWELL_TENTHS;
                    response[18] = (solenoid_ext.special_mask & SOLENOID_FLAG_INVERT_SW) ? 1 : 0;
                    #ifdef SOLENOID_SWITCH_PIN
                    response[19] = readPin(SOLENOID_SWITCH_PIN) ? 0 : 1;
                    #else
                    response[19] = 0xFF;
                    #endif
                }
            }
            #endif
            break;
        case UTIL_COMM_TEST_SOLENOID:
            #ifdef SOLENOID_ENABLE
            {
                #ifdef USING_SOLENOID_ENABLE_PIN
                if (!sol_power_on) {
                    writePin(USING_SOLENOID_ENABLE_PIN, 1);
                    sol_power_on = true;
                    wait_ms(12);
                }
                #endif
                if (data[4] == 2) {
                    uint16_t dt = data[5] | ((uint16_t)data[6] << 8);
                    if (dt == 0) {
                        dt = haptic_get_dwell_tenths();
                    }
                    solenoid_fire_tenths(dt);
                } else {
                    uint8_t dwell = data[3];
                    if (dwell == 0) {
                        solenoid_fire_tenths(haptic_get_dwell_tenths());
                    } else {
                        if (dwell < SOLENOID_MIN_DWELL) dwell = SOLENOID_MIN_DWELL;
                        if (dwell > SOLENOID_MAX_DWELL) dwell = SOLENOID_MAX_DWELL;
                        solenoid_fire_tenths((uint16_t)dwell * 10);
                    }
                }
                response[2] = UTIL_COMM_RESPONSE_OK;
            }
            #endif
            break;
        case UTIL_COMM_GET_PRESETS:
            #ifdef SOLENOID_ENABLE
            solenoid_presets_ensure_loaded();
            response[2] = UTIL_COMM_RESPONSE_OK;
            for (uint8_t i = 0; i < 4; i++) {
                response[3 + i * 2] = solenoid_presets[i] & 0xFF;
                response[4 + i * 2] = (solenoid_presets[i] >> 8) & 0xFF;
            }
            #endif
            break;
        case UTIL_COMM_SET_PRESETS:
            #ifdef SOLENOID_ENABLE
            solenoid_presets_ensure_loaded();
            for (uint8_t i = 0; i < 4; i++) {
                uint16_t val = data[3 + i * 2] | ((uint16_t)data[4 + i * 2] << 8);
                if (val != 0xFFFF) {
                    solenoid_presets[i] = clamp_preset_tenths(val);
                }
            }
            solenoid_presets_save();
            response[2] = UTIL_COMM_RESPONSE_OK;
            for (uint8_t i = 0; i < 4; i++) {
                response[3 + i * 2] = solenoid_presets[i] & 0xFF;
                response[4 + i * 2] = (solenoid_presets[i] >> 8) & 0xFF;
            }
            #endif
            break;
        default:
            break;
    }
#ifdef VIA_ENABLE
    memcpy(data, response, sizeof(response));
#else
    raw_hid_send(response, sizeof(response));
#endif
}
