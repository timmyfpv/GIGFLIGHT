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

#include <cstdint>
#include <vector>

#include "gtest/gtest.h"

extern "C" {
#include "platform.h"
#include "common/streambuf.h"
#include "sensors/gyro_stream.h"

static uint32_t now;
uint32_t micros(void) { return now; }
}

struct Answer { unsigned rate, scale; uint32_t first, at; std::vector<int16_t> v; };

static Answer ask(uint32_t rate = 8000)
{
    static uint8_t bytes[4096];
    sbuf_t buf = { .ptr = bytes, .end = bytes + sizeof(bytes) };
    gyroStreamRead(&buf, rate, now);
    sbufSwitchToReader(&buf, bytes);
    Answer a;
    a.rate = sbufReadU16(&buf); a.scale = sbufReadU8(&buf); a.first = sbufReadU32(&buf); a.at = sbufReadU32(&buf);
    while (sbufBytesRemaining(&buf)) a.v.push_back(sbufReadU16(&buf));
    return a;
}
static void feed(int n, float x, float y = 0, float z = 0)
{
    const float dps[3] = { x, y, z };
    while (n--) { now += 125; gyroStreamPush(dps); }
}
class GyroStreamTest : public ::testing::Test { void SetUp() override { gyroStreamLapsed(now, true); } };

TEST_F(GyroStreamTest, NothingIsKeptUntilSomebodyAsks)
{
    feed(100, 5);
    EXPECT_FALSE(gyroStreamLapsed(now, false));
    const Answer a = ask();
    EXPECT_EQ(a.rate, 4000u); EXPECT_EQ(a.scale, 16u); EXPECT_TRUE(a.v.empty());
}
TEST_F(GyroStreamTest, TwoSamplesBecomeOneAndTheOrderIsKept)
{
    ask();
    feed(1, 1, -2, 0.5f); feed(1, 3, -4, 0.5f); feed(2, -2000, 2500, 0); feed(1, 9);
    const Answer a = ask();
    EXPECT_EQ(a.v, (std::vector<int16_t>{ 32, -48, 8, -32000, 32767, 0 }));
    EXPECT_EQ(a.first, 0u); EXPECT_EQ(a.at, now - 125);
    feed(1, 9);
    EXPECT_EQ(ask().first, 2u);
}
TEST_F(GyroStreamTest, SlowSensorsAreNotThinnedOut)
{
    EXPECT_EQ(ask(3200).rate, 3200u);
    feed(3, 1);
    EXPECT_EQ(ask(3200).v.size(), 9u);
}
TEST_F(GyroStreamTest, LongAnswersComeInPartsAndAGapShowsInTheNumbers)
{
    ask();
    feed(400, 1);
    const Answer a = ask(), b = ask();
    EXPECT_EQ(a.v.size(), 480u); EXPECT_EQ(b.first, 160u); EXPECT_EQ(b.v.size(), 120u);
    EXPECT_EQ(b.at - a.at, 40u * 250);
    feed(4000, 1);
    EXPECT_EQ(ask().first, 200u + 2000 - 1024);
}
TEST_F(GyroStreamTest, SilenceIsReportedOnce)
{
    ask();
    now += GYRO_STREAM_TIMEOUT_US - 1;
    EXPECT_FALSE(gyroStreamLapsed(now, false));
    ask();
    now += GYRO_STREAM_TIMEOUT_US;
    EXPECT_TRUE(gyroStreamLapsed(now, false));
    EXPECT_FALSE(gyroStreamLapsed(now, false));
    feed(4, 7);
    EXPECT_TRUE(ask().v.empty()); // it starts from the beginning
}
TEST_F(GyroStreamTest, StoppedOnPurposeSaysNothing)
{
    ask();
    EXPECT_FALSE(gyroStreamLapsed(now, true));
    now += 2 * GYRO_STREAM_TIMEOUT_US;
    EXPECT_FALSE(gyroStreamLapsed(now, false));
}
TEST_F(GyroStreamTest, TimeMayWrapAround)
{
    now = UINT32_MAX - 1000;
    ask();
    now += 2000;
    EXPECT_FALSE(gyroStreamLapsed(now, false));
    now += GYRO_STREAM_TIMEOUT_US;
    EXPECT_TRUE(gyroStreamLapsed(now, false));
}
