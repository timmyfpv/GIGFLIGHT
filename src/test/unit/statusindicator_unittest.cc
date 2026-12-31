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
 * If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdint.h>
#include <stdbool.h>
#include <string>

extern "C" {
    #include "platform.h"
    #include "drivers/light_led.h"
    #include "fc/runtime_config.h"
    #include "io/statusindicator.h"

    uint8_t armingFlags;
    static uint32_t nowMs;
    static bool binding, linked, on;
    static uint32_t shown;

    uint32_t millis(void) { return nowMs; }
    uint32_t micros(void) { return nowMs * 1000; }
    bool isRxReceivingSignal(void) { return linked; }
    bool expressLrsIsBinding(void) { return binding; }
    void ws2812StatusLedWrite(uint32_t rgb) { shown = rgb; }
    void ledSet(int, bool state) { on = state; shown = statusLedWs2812Colour(on); }
    void ledToggle(int) { ledSet(0, !on); }
}

#include "gtest/gtest.h"

// One letter for every 50 ms, which is how often the LED is updated without a link
static std::string watch(int ms)
{
    std::string seen;
    for (const uint32_t end = nowMs + ms; nowMs < end; nowMs += 50) {
        warningLedUpdate();
        seen += shown == 0x300040 ? 'P' : shown == 0x402000 ? 'A' : shown == 0x000040 ? 'B' : shown == 0x003000 ? 'G' : shown ? '?' : '.';
    }
    return seen;
}

TEST(StatusIndicatorTest, BindModeBlinksTwice)
{
    nowMs = 1200000;
    warningLedFlash(); // a board without a radio cannot arm either
    binding = true;
    EXPECT_EQ("PPP...PPP...............", watch(1200));
    EXPECT_EQ("PPP...PPP...............", watch(1200));

    // Bound: the usual colours, at once
    binding = false;
    const std::string after = watch(1000);
    EXPECT_EQ(std::string::npos, after.find_first_not_of("AB")) << after;
    EXPECT_NE(std::string::npos, after.find('A'));
    EXPECT_NE(std::string::npos, after.find('B'));

    linked = true;
    warningLedDisable();
    watch(600);
    EXPECT_EQ("GG", watch(100));
}

TEST(StatusIndicatorTest, ArmedIsNeverBindMode)
{
    ENABLE_ARMING_FLAG(ARMED);
    binding = true;
    warningLedEnable();
    watch(600);
    EXPECT_EQ("??", watch(100)); // red
}
