/* Copyright 2018 mtdjr - modified by ishtob
 * Driver for solenoid written for QMK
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

#include "timer.h"
#include "solenoid.h"
#include "haptic.h"

#if defined(__AVR_ATmega32U4__)
#    include <avr/io.h>
#    include <avr/interrupt.h>
#    include <util/atomic.h>
#endif

bool     solenoid_on           = false;
bool     solenoid_buzzing      = false;
uint16_t solenoid_start        = 0;
uint8_t  solenoid_dwell        = SOLENOID_DEFAULT_DWELL;
uint16_t solenoid_dwell_tenths = SOLENOID_DEFAULT_DWELL * 10;

extern haptic_config_t haptic_config;

static uint16_t clamp_dwell_tenths(uint16_t dwell_tenths) {
    if (dwell_tenths < SOLENOID_MIN_DWELL_TENTHS) return SOLENOID_MIN_DWELL_TENTHS;
    if (dwell_tenths > SOLENOID_MAX_DWELL_TENTHS) return SOLENOID_MAX_DWELL_TENTHS;
    return dwell_tenths;
}

#if defined(__AVR_ATmega32U4__)
/* Timer3 CTC mode with prescaler 64: at 16 MHz, 250 kHz = 25 ticks per 0.1 ms. */
#    define SOLENOID_TICKS_PER_TENTH ((F_CPU / 64UL) / 10000UL)

typedef enum {
    SOL_IDLE = 0,
    SOL_ON,
    SOL_COOLDOWN,
} sol_hw_state_t;

static volatile sol_hw_state_t sol_hw_state = SOL_IDLE;
static volatile uint16_t       sol_queue[SOLENOID_QUEUE_SIZE];
static volatile uint8_t        sol_q_head  = 0;
static volatile uint8_t        sol_q_tail  = 0;
static volatile uint8_t        sol_q_count = 0;

static void sol_timer3_stop(void) {
    TCCR3B = 0;
    TIMSK3 = 0;
}

static void sol_timer3_start_tenths(uint16_t tenths) {
    tenths         = clamp_dwell_tenths(tenths);
    uint32_t ticks = (uint32_t)tenths * SOLENOID_TICKS_PER_TENTH;
    if (ticks < 1) ticks = 1;
    if (ticks > 65536UL) ticks = 65536UL;

    TCCR3B = 0;
    TCCR3A = 0;
    TCNT3  = 0;
    OCR3A  = (uint16_t)(ticks - 1);
    TIFR3  = _BV(OCF3A);
    TIMSK3 = _BV(OCIE3A);
    TCCR3B = _BV(WGM32) | _BV(CS31) | _BV(CS30);
}

ISR(TIMER3_COMPA_vect) {
    if (sol_hw_state == SOL_ON) {
        writePinLow(SOLENOID_PIN);
        sol_hw_state = SOL_COOLDOWN;
        sol_timer3_start_tenths(SOLENOID_COOLDOWN_TENTHS);
    } else if (sol_hw_state == SOL_COOLDOWN) {
        if (sol_q_count > 0) {
            uint16_t next_dwell = sol_queue[sol_q_head];
            sol_q_head          = (sol_q_head + 1) % SOLENOID_QUEUE_SIZE;
            sol_q_count--;
            sol_hw_state = SOL_ON;
            writePinHigh(SOLENOID_PIN);
            sol_timer3_start_tenths(next_dwell);
        } else {
            sol_timer3_stop();
            sol_hw_state = SOL_IDLE;
            solenoid_on  = false;
        }
    } else {
        sol_timer3_stop();
        writePinLow(SOLENOID_PIN);
        sol_hw_state = SOL_IDLE;
        solenoid_on  = false;
    }
}
#endif

void solenoid_buzz_on(void) { haptic_set_buzz(1); }

void solenoid_buzz_off(void) { haptic_set_buzz(0); }

void solenoid_set_buzz(int buzz) { haptic_set_buzz(buzz); }

void solenoid_set_dwell(uint8_t dwell) {
    solenoid_dwell        = dwell;
    solenoid_dwell_tenths = (uint16_t)dwell * 10;
}

void solenoid_set_dwell_tenths(uint16_t dwell_tenths) {
    dwell_tenths          = clamp_dwell_tenths(dwell_tenths);
    solenoid_dwell_tenths = dwell_tenths;
    solenoid_dwell        = (uint8_t)(dwell_tenths / 10);
}

uint16_t solenoid_get_dwell_tenths(void) { return solenoid_dwell_tenths; }

void solenoid_stop(void) {
#if defined(__AVR_ATmega32U4__)
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        sol_timer3_stop();
        writePinLow(SOLENOID_PIN);
        sol_hw_state     = SOL_IDLE;
        solenoid_on      = false;
        solenoid_buzzing = false;
        sol_q_head       = 0;
        sol_q_tail       = 0;
        sol_q_count      = 0;
    }
#else
    writePinLow(SOLENOID_PIN);
    solenoid_on      = false;
    solenoid_buzzing = false;
#endif
}

void solenoid_fire_tenths(uint16_t dwell_tenths) {
    dwell_tenths = clamp_dwell_tenths(dwell_tenths);

#if defined(__AVR_ATmega32U4__)
    if (haptic_config.buzz) {
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
            if (sol_hw_state != SOL_IDLE) {
                sol_timer3_stop();
                writePinLow(SOLENOID_PIN);
                sol_hw_state = SOL_IDLE;
                solenoid_on  = false;
                sol_q_head   = 0;
                sol_q_tail   = 0;
                sol_q_count  = 0;
            }
        }
        uint16_t ms = (dwell_tenths + 5) / 10;
        if (ms < 1) ms = 1;
        solenoid_dwell = (uint8_t)ms;
        if (solenoid_buzzing) return;

        solenoid_on      = true;
        solenoid_buzzing = true;
        solenoid_start   = timer_read();
        writePinHigh(SOLENOID_PIN);
        return;
    }

    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        if (sol_hw_state == SOL_IDLE) {
            sol_hw_state = SOL_ON;
            solenoid_on  = true;
            writePinHigh(SOLENOID_PIN);
            sol_timer3_start_tenths(dwell_tenths);
        } else if (sol_q_count < SOLENOID_QUEUE_SIZE) {
            sol_queue[sol_q_tail] = dwell_tenths;
            sol_q_tail            = (sol_q_tail + 1) % SOLENOID_QUEUE_SIZE;
            sol_q_count++;
        }
    }
#else
    if (!haptic_config.buzz && solenoid_on) return;
    if (haptic_config.buzz && solenoid_buzzing) return;

    uint16_t ms = (dwell_tenths + 5) / 10;
    if (ms < 1) ms = 1;
    solenoid_dwell   = (uint8_t)ms;
    solenoid_on      = true;
    solenoid_buzzing = true;
    solenoid_start   = timer_read();
    writePinHigh(SOLENOID_PIN);
#endif
}

void solenoid_fire(void) { solenoid_fire_tenths(solenoid_dwell_tenths); }

void solenoid_check(void) {
    uint16_t elapsed = 0;

#if defined(__AVR_ATmega32U4__)
    if (!haptic_config.buzz) return;
#endif

    if (!solenoid_on) return;

    elapsed = timer_elapsed(solenoid_start);

    // Check if it's time to finish this solenoid click cycle
    if (elapsed > solenoid_dwell) {
        solenoid_stop();
        return;
    }

    // Check whether to buzz the solenoid on and off
    if (haptic_config.buzz) {
        if ((elapsed % (SOLENOID_BUZZ_ACTUATED + SOLENOID_BUZZ_NONACTUATED)) < SOLENOID_BUZZ_ACTUATED) {
            if (!solenoid_buzzing) {
                solenoid_buzzing = true;
                writePinHigh(SOLENOID_PIN);
            }
        } else {
            if (solenoid_buzzing) {
                solenoid_buzzing = false;
                writePinLow(SOLENOID_PIN);
            }
        }
    }
}

void solenoid_setup(void) {
#if defined(__AVR_ATmega32U4__)
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        sol_timer3_stop();
        sol_hw_state     = SOL_IDLE;
        solenoid_on      = false;
        solenoid_buzzing = false;
        sol_q_head       = 0;
        sol_q_tail       = 0;
        sol_q_count      = 0;
    }
#endif
    setPinOutput(SOLENOID_PIN);
    writePinLow(SOLENOID_PIN);
    solenoid_fire();
}

void solenoid_shutdown(void) { solenoid_stop(); }
