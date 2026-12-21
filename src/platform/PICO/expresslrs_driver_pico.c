/*
 * This file is part of Betaflight.
 *
 * Betaflight is free software. You can redistribute this software
 * and/or modify this software under the terms of the GNU General
 * Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later
 * version.
 *
 * Betaflight is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this software.
 *
 * If not, see <http://www.gnu.org/licenses/>.
 */

/*
 * ExpressLRS tick/tock timer for RP2350.
 *
 * The common implementation (drivers/rx/expresslrs_driver.c) reloads the period
 * of a hardware timer on each update event. The PICO platform has no such timer,
 * so a TIMER0 alarm is used instead. Each alarm is re-armed at an absolute target
 * (previous target + next period), so interrupt latency does not accumulate into
 * drift, and the timebase is the same 1 MHz counter that backs micros().
 */

#include <stdbool.h>
#include <stdint.h>

#include "platform.h"

#if defined(USE_RX_EXPRESSLRS) && defined(USE_RX_EXPRESSLRS_PLATFORM_TIMER)

#include "build/debug.h"

#include "common/maths.h"
#include "common/utils.h"

#include "drivers/nvic.h"
#include "drivers/timer.h"
#include "drivers/rx/expresslrs_driver.h"

#include "hardware/irq.h"
#include "hardware/sync.h"
#include "hardware/timer.h"

#define TIMER_INTERVAL_US_DEFAULT 20000
#define TICK_TOCK_COUNT 2

typedef enum {
    TICK,
    TOCK
} tickTock_e;

typedef struct elrsTimerState_s {
    bool running;
    volatile tickTock_e tickTock;
    uint32_t intervalUs;
    int32_t frequencyOffsetTicks;
    int32_t phaseShiftUs;
    uint32_t eventUs;   // time of the last tick/tock (or resume)
    uint32_t targetUs;  // time the alarm is armed for
} elrsTimerState_t;

typedef struct elrsPhaseShiftLimits_s {
    int32_t min;
    int32_t max;
} elrsPhaseShiftLimits_t;

static elrsPhaseShiftLimits_t phaseShiftLimits;

static elrsTimerState_t timerState = {
    .running = false,
    .tickTock = TOCK, // Start on TOCK (in ELRS isTick is initialised to false)
    .intervalUs = TIMER_INTERVAL_US_DEFAULT,
};

static int alarmNum = -1;
static uint32_t alarmMask;

void expressLrsTimerDebug(void)
{
    DEBUG_SET(DEBUG_RX_EXPRESSLRS_PHASELOCK, 2, timerState.frequencyOffsetTicks);
    DEBUG_SET(DEBUG_RX_EXPRESSLRS_PHASELOCK, 3, timerState.phaseShiftUs);
}

static void expressLrsRecalculatePhaseShiftLimits(void)
{
    phaseShiftLimits.max = (timerState.intervalUs / TICK_TOCK_COUNT);
    phaseShiftLimits.min = -phaseShiftLimits.max;
}

// Arm the alarm periodUs after the last event. An alarm only fires on an exact
// match with the counter, so a target already in the past is forced instead.
FAST_CODE static void expressLrsArmAlarm(int32_t periodUs)
{
    timerState.targetUs = timerState.eventUs + periodUs;
    timer_hw->alarm[alarmNum] = timerState.targetUs;
    if ((int32_t)(timerState.targetUs - timer_hw->timerawl) <= 0) {
        hw_set_bits(&timer_hw->intf, alarmMask);
    }
}

static void expressLrsDisarmAlarm(void)
{
    timer_hw->armed = alarmMask;
    hw_clear_bits(&timer_hw->intf, alarmMask);
    timer_hw->intr = alarmMask;
}

FAST_IRQ_HANDLER static void expressLrsAlarmIrqHandler(void)
{
    hw_clear_bits(&timer_hw->intf, alarmMask);
    timer_hw->intr = alarmMask;

    if (!timerState.running) {
        return;
    }

    timerState.eventUs = timerState.targetUs;

    if (timerState.tickTock == TICK) {
        expressLrsArmAlarm((timerState.intervalUs / TICK_TOCK_COUNT) + timerState.frequencyOffsetTicks);

        // this is 180 out of phase with the other callback, occurs mid-packet reception
        expressLrsOnTimerTickISR();

        timerState.tickTock = TOCK;
    } else {
        expressLrsArmAlarm((timerState.intervalUs / TICK_TOCK_COUNT) + timerState.phaseShiftUs + timerState.frequencyOffsetTicks);

        timerState.phaseShiftUs = 0;

        expressLrsOnTimerTockISR();

        timerState.tickTock = TICK;
    }
}

void expressLrsUpdateTimerInterval(uint16_t intervalUs)
{
    timerState.intervalUs = intervalUs;
    expressLrsRecalculatePhaseShiftLimits();

    // Match the reload-register behaviour: the period in progress becomes half the new interval.
    if (timerState.running) {
        const uint32_t irqState = save_and_disable_interrupts();
        expressLrsArmAlarm(timerState.intervalUs / TICK_TOCK_COUNT);
        restore_interrupts(irqState);
    }
}

void expressLrsUpdatePhaseShift(int32_t newPhaseShift)
{
    timerState.phaseShiftUs = constrain(newPhaseShift, phaseShiftLimits.min, phaseShiftLimits.max);
}

void expressLrsTimerIncreaseFrequencyOffset(void)
{
    timerState.frequencyOffsetTicks++;
}

void expressLrsTimerDecreaseFrequencyOffset(void)
{
    timerState.frequencyOffsetTicks--;
}

void expressLrsTimerResetFrequencyOffset(void)
{
    timerState.frequencyOffsetTicks = 0;
}

bool expressLrsTimerIsRunning(void)
{
    return timerState.running;
}

void expressLrsTimerStop(void)
{
    timerState.running = false;
    expressLrsDisarmAlarm();
}

void expressLrsTimerResume(void)
{
    const uint32_t irqState = save_and_disable_interrupts();

    timerState.tickTock = TOCK;
    timerState.running = true;
    timerState.eventUs = timer_hw->timerawl;
    expressLrsArmAlarm(timerState.intervalUs / TICK_TOCK_COUNT);

    restore_interrupts(irqState);
}

void expressLrsInitialiseTimer(const timerHardware_t *timHw, timerOvrHandlerRec_t *timerUpdateCb)
{
    UNUSED(timHw);
    UNUSED(timerUpdateCb);

    if (alarmNum < 0) {
        alarmNum = hardware_alarm_claim_unused(true);
        alarmMask = 1u << alarmNum;
    }

    expressLrsDisarmAlarm();
    hw_set_bits(&timer_hw->inte, alarmMask);

    const uint irq = hardware_alarm_get_irq_num(alarmNum);
    irq_set_exclusive_handler(irq, expressLrsAlarmIrqHandler);
    irq_set_priority(irq, NVIC_PRIO_TIMER);

    expressLrsUpdateTimerInterval(timerState.intervalUs);
}

void expressLrsTimerEnableIRQs(const timerHardware_t *timHw)
{
    UNUSED(timHw);

    irq_set_enabled(hardware_alarm_get_irq_num(alarmNum), true);
}

#endif // USE_RX_EXPRESSLRS && USE_RX_EXPRESSLRS_PLATFORM_TIMER
