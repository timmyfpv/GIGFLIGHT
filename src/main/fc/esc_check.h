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

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common/time.h"

// The ESCs of the GIGFPV AIO test their own switches, motor wires and feedback pins while the motor stands still,
// and say what they found in the extended DShot telemetry (Src/selftest.c of GIGFLIGHT-ESC).
// They send bit 7, four bits for what it is, and one bit for each phase. Or, when they could not measure, bit 6,
// two bits for the reason and four for a voltage.
#define ESC_CHECK_SILENT        0       // nothing was heard: another firmware, or not asked yet
#define ESC_CHECK_UNABLE        1       // it runs the test, but there is nothing to measure. Normal without a battery
#define ESC_CHECK_REASON        0x40    // could not measure either, but says why
#define ESC_CHECK_REASONS       3
#define ESC_CHECK_GOOD          0x80

typedef enum {
    ESC_FAULT_NONE = 0,
    ESC_FAULT_NO_MOTOR,
    ESC_FAULT_WIRE,
    ESC_FAULT_COMMON,
    ESC_FAULT_FEEDBACK,
    ESC_FAULT_DEAD,
    ESC_FAULT_LOW_SIDE,
    ESC_FAULT_HIGH_SIDE,
    ESC_FAULT_STUCK,
    ESC_FAULT_COUNT
} escFault_e;

#define ESC_CHECK_FAULT(result)     (((result) >> 3) & 0x0f)
#define ESC_CHECK_PHASES(result)    ((result) & 0x07)

void escCheckUpdate(timeUs_t now);              // asks and listens while the motors stand still
void escCheckArming(void);                      // right after dshotCleanTelemetryData()
uint8_t escCheckResult(unsigned motor);         // ESC_CHECK_SILENT, ESC_CHECK_UNABLE, or what the ESC sent
bool escCheckWarning(char *text);               // the first motor with a fault, for the OSD
