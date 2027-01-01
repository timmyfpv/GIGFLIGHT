/*
 * This file is part of GIGFLIGHT.
 *
 * Cleanflight and Betaflight are free software. You can redistribute
 * this software and/or modify this software under the terms of the
 * GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option)
 * any later version.
 *
 * Cleanflight, Betaflight and INAV are distributed in the hope that they
 * will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this software.
 *
 * If not, see <http://www.gnu.org/licenses/>.
 */

#include <string.h>

#include "platform.h"

#ifdef USE_ESC_CHECK

#include "common/maths.h"
#include "common/printf.h"
#include "common/utils.h"

#include "drivers/dshot.h"
#include "drivers/dshot_command.h"
#include "drivers/motor.h"

#include "fc/runtime_config.h"

#include "flight/mixer.h"

#include "pg/motor.h"

#include "sensors/battery.h"

#include "esc_check.h"

#define LISTEN_US       (100 * 1000)        // the ESCs say it about twenty times a second
#define STALE_US        (3 * 1000 * 1000)   // without a word for so long the last one no longer counts
#define ASK_US          (3 * 1000 * 1000)
#define ASK_SELDOM_US   (30 * 1000 * 1000)
#define ASK_OFTEN       5                   // ESCs with another firmware never answer

#define HEARD           (1 << DSHOT_TELEMETRY_TYPE_DEBUG1)
#define EXTENDED        (1 << DSHOT_TELEMETRY_TYPE_STATE_EVENTS)

static uint8_t results[MAX_SUPPORTED_MOTORS];
static timeUs_t heardAt[MAX_SUPPORTED_MOTORS];
static timeUs_t listenedAt, askedAt;
static uint8_t asked;
static bool turnedOn;
static bool powered;

// From here on the two kinds of answer are told apart. Speeds always have the bit set that says so, which means
// that this is right whether or not the ESC has switched.
static void expectExtended(void)
{
    for (unsigned i = 0; i < MIN(getMotorCount(), ARRAYLEN(results)); i++) {
        dshotTelemetryState.motorState[i].telemetryTypes |= EXTENDED;
    }
}

void escCheckUpdate(timeUs_t now)
{
    if (cmpTimeUs(now, listenedAt) < LISTEN_US) {
        return;
    }
    listenedAt = now;
    const bool battery = getBatteryState() < BATTERY_NOT_PRESENT;
    if (battery && !powered) {
        // The ESCs start only now, after the board ran on USB for a while.
        asked = 0;
    }
    powered = battery;
    if (!useDshotTelemetry || !isMotorProtocolDshot() || ARMING_FLAG(ARMED) || areMotorsRunning() || !dshotStreamingCommandsAreEnabled()) {
        return;
    }

    bool silent = false;
    for (unsigned i = 0; i < MIN(getMotorCount(), ARRAYLEN(results)); i++) {
        dshotTelemetryMotorState_t *state = &dshotTelemetryState.motorState[i];
        if (state->telemetryTypes & HEARD) {
            state->telemetryTypes &= ~HEARD;
            const uint8_t said = state->telemetryData[DSHOT_TELEMETRY_TYPE_DEBUG1];
            const bool result = said & ESC_CHECK_GOOD && ESC_CHECK_FAULT(said) < ESC_FAULT_COUNT;
            const bool reason = !(said & ESC_CHECK_GOOD) && said & ESC_CHECK_REASON && ((said >> 4) & 0x03) < ESC_CHECK_REASONS;
            if (said == 0 || result || reason) {
                results[i] = said ? said : ESC_CHECK_UNABLE;
                heardAt[i] = now;
                continue;
            }
        }
        if (results[i] == ESC_CHECK_SILENT || cmpTimeUs(now, heardAt[i]) > STALE_US) {
            results[i] = ESC_CHECK_SILENT;
            silent = true;
        }
    }
    if (!silent) {
        asked = 0;
        return;
    }
    if (askedAt && cmpTimeUs(now, askedAt) < (asked < ASK_OFTEN ? ASK_US : ASK_SELDOM_US)) {
        return;
    }
    askedAt = now ? now : 1;
    asked = MIN(asked + 1, ASK_OFTEN);
    turnedOn = true;
    expectExtended();
    dshotCommandWrite(ALL_MOTORS, getMotorCount(), DSHOT_CMD_EXTENDED_TELEMETRY_ENABLE, DSHOT_CMD_TYPE_INLINE);
}

void escCheckArming(void)
{
    if (!turnedOn) {
        return;
    }
    expectExtended();
    if (!motorConfig()->dev.useDshotEdt) {
        // Every answer is a speed again, as the pilot has it set.
        dshotCommandWrite(ALL_MOTORS, getMotorCount(), DSHOT_CMD_EXTENDED_TELEMETRY_DISABLE, DSHOT_CMD_TYPE_INLINE);
    }
}

uint8_t escCheckResult(unsigned motor)
{
    return motor < ARRAYLEN(results) ? results[motor] : ESC_CHECK_SILENT;
}

bool escCheckWarning(char *text)
{
    // A fault of the board goes before a motor that is not there.
    for (int missing = 0; missing < 2; missing++) {
        for (unsigned i = 0; i < MIN(getMotorCount(), ARRAYLEN(results)); i++) {
            const uint8_t result = results[i];
            const unsigned fault = result & ESC_CHECK_GOOD ? ESC_CHECK_FAULT(result) : ESC_FAULT_NONE;
            if (fault == ESC_FAULT_NONE || (fault == ESC_FAULT_NO_MOTOR) != (missing == 1)) {
                continue;
            }
            if (missing) {
                tfp_sprintf(text, "NO MOTOR %d", i + 1);
                return true;
            }
            char phases[4] = "";
            for (unsigned p = 0, n = 0; p < 3; p++) {
                if (ESC_CHECK_PHASES(result) & (1 << p)) {
                    phases[n++] = 'A' + p;
                    phases[n] = '\0';
                }
            }
            const char *what = fault == ESC_FAULT_WIRE ? "WIRE" : fault == ESC_FAULT_FEEDBACK || fault == ESC_FAULT_COMMON ? "SENSE" : "PHASE";
            tfp_sprintf(text, "M%d %s %s", i + 1, what, phases);
            return true;
        }
    }
    return false;
}

#endif // USE_ESC_CHECK
