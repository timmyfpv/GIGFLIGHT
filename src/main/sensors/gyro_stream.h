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

#include "common/streambuf.h"
#include "common/time.h"

// The raw gyro for looking at vibration on the bench: before every filter, a few thousand samples a second.
// It runs only while somebody asks for it. The motors may then be turned from the same place, so when the
// questions stop the caller has to stop the motors too.

#define GYRO_STREAM_SCALE       16      // steps for one degree a second, close to what the sensor itself resolves
#define GYRO_STREAM_MAX_HZ      4000
#define GYRO_STREAM_TIMEOUT_US  500000

// Called for every gyro sample.
void gyroStreamPush(const float *dps);
// U16 samples a second, U8 steps for one degree a second, U32 number of the first sample, U32 microseconds
// at the end of the last one, then S16 x, y, z for each. The first question only starts it.
void gyroStreamRead(sbuf_t *dst, uint32_t sampleRateHz, timeUs_t now);
// True once, when it ran and nobody has asked for a while. `stop` ends it at once, without saying so.
bool gyroStreamLapsed(timeUs_t now, bool stop);
