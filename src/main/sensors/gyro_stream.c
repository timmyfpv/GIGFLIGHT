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

#include "platform.h"

#ifdef USE_GYRO_STREAM

#include <math.h>

#include "common/axis.h"
#include "common/maths.h"
#include "common/time.h"
#include "common/utils.h"

#include "drivers/time.h"

#include "sensors/gyro_stream.h"

#define STREAM_LENGTH   1024    // a quarter of a second at the full rate. A power of two.
#define STREAM_REPLY    160     // samples in one answer, just under 1 kB

// gyroUpdate() and MSP are tasks of the same scheduler, so neither can interrupt the other.
static int16_t samples[STREAM_LENGTH][XYZ_AXIS_COUNT];
static uint32_t written, sent;
static timeUs_t writtenAt, askedAt;
static float sum[XYZ_AXIS_COUNT];
static uint8_t every, summed;
static bool running;

FAST_CODE void gyroStreamPush(const float *dps)
{
    if (!running) {
        return;
    }
    for (int axis = 0; axis < XYZ_AXIS_COUNT; axis++) {
        sum[axis] += dps[axis];
    }
    if (++summed < every) {
        return;
    }
    for (int axis = 0; axis < XYZ_AXIS_COUNT; axis++) {
        samples[written % STREAM_LENGTH][axis] = constrain(lrintf(sum[axis] * GYRO_STREAM_SCALE / summed), INT16_MIN, INT16_MAX);
        sum[axis] = 0;
    }
    summed = 0;
    written++;
    writtenAt = micros();
}

void gyroStreamRead(sbuf_t *dst, uint32_t sampleRateHz, timeUs_t now)
{
    askedAt = now;
    if (!running) {
        every = constrain((sampleRateHz + GYRO_STREAM_MAX_HZ - 1) / GYRO_STREAM_MAX_HZ, 1, UINT8_MAX);
        written = sent = summed = 0;
        writtenAt = now;
        for (int axis = 0; axis < XYZ_AXIS_COUNT; axis++) {
            sum[axis] = 0;
        }
        running = true;
    }
    if (written - sent > STREAM_LENGTH) {
        sent = written - STREAM_LENGTH; // the numbers show the gap
    }
    const uint32_t count = MIN(written - sent, (uint32_t)STREAM_REPLY);

    sbufWriteU16(dst, sampleRateHz / every);
    sbufWriteU8(dst, GYRO_STREAM_SCALE);
    sbufWriteU32(dst, sent);
    // The time of the newest sample there is, moved back to the last one in this answer.
    sbufWriteU32(dst, writtenAt - (sampleRateHz ? (uint32_t)((uint64_t)(written - sent - count) * every * 1000000 / sampleRateHz) : 0));
    for (uint32_t i = 0; i < count; i++, sent++) {
        for (int axis = 0; axis < XYZ_AXIS_COUNT; axis++) {
            sbufWriteU16(dst, samples[sent % STREAM_LENGTH][axis]);
        }
    }
}

bool gyroStreamLapsed(timeUs_t now, bool stop)
{
    if (!running || (!stop && cmpTimeUs(now, askedAt) < GYRO_STREAM_TIMEOUT_US)) {
        return false;
    }
    running = false;
    return !stop;
}

#endif // USE_GYRO_STREAM
