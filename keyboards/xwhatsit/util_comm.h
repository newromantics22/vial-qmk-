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

#ifndef UTIL_COMM_H
#define UTIL_COMM_H

#define UTIL_COMM_VERSION_MAJOR 2
#define UTIL_COMM_VERSION_MID 0
#define UTIL_COMM_VERSION_MINOR 5


#define UTIL_COMM_MAGIC { 0x55, 0xAA }

enum command {
    UTIL_COMM_GET_VERSION = 0x11,
    UTIL_COMM_ENTER_BOOTLOADER,
    UTIL_COMM_DISABLE_KEYBOARD,
    UTIL_COMM_ENABLE_KEYBOARD,
    UTIL_COMM_GET_KEYSTATE,
    UTIL_COMM_GET_THRESHOLDS,
    UTIL_COMM_GET_KEYBOARD_FILENAME,
    UTIL_COMM_ERASE_EEPROM,
    UTIL_COMM_GET_SIGNAL_VALUE,
    UTIL_COMM_GET_KEYBOARD_DETAILS,
    UTIL_COMM_SHIFT_DATA,
    UTIL_COMM_SET_DAC_VALUE,
    UTIL_COMM_GET_ROW_STATE,
    UTIL_COMM_SHIFT_DATA_EXT,
    UTIL_COMM_GET_SOLENOID = 0x20,
    UTIL_COMM_SET_SOLENOID = 0x21,
    UTIL_COMM_TEST_SOLENOID = 0x22,
    UTIL_COMM_GET_PRESETS = 0x23,
    UTIL_COMM_SET_PRESETS = 0x24,
};

enum response {
    UTIL_COMM_RESPONSE_OK = 0x22,
    UTIL_COMM_RESPONSE_ERROR
};

#define SOLENOID_KEY_MODE_ALL            0
#define SOLENOID_KEY_MODE_SPECIAL_ONLY   1
#define SOLENOID_KEY_MODE_ALWAYS_SPECIAL 2

#define SOLENOID_SPEC_ENTER  (1 << 0)
#define SOLENOID_SPEC_SPACE  (1 << 1)
#define SOLENOID_SPEC_BKSP   (1 << 2)
#define SOLENOID_SPEC_TAB    (1 << 3)
#define SOLENOID_SPEC_ESC    (1 << 4)
#define SOLENOID_SPEC_MODS   (1 << 5)
#define SOLENOID_FLAG_INVERT_SW (1 << 6)

#ifdef SOLENOID_ENABLE
uint8_t solenoid_ext_cycle_mode(void);
void solenoid_ext_init(void);
void solenoid_ext_task(void);
void solenoid_ext_apply_preset(uint8_t slot);
#endif

#endif
