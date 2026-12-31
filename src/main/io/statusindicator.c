/*
 * This file is part of Cleanflight and Betaflight.
 *
 * Cleanflight and Betaflight are free software. You can redistribute
 * this software and/or modify this software under the terms of the
 * GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option)
 * any later version.
 *
 * Cleanflight and Betaflight are distributed in the hope that they
 * will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this software.
 *
 * If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdbool.h>
#include <stdint.h>

#include "platform.h"

#include "drivers/light_led.h"
#include "drivers/time.h"

#ifdef USE_STATUS_LED_WS2812
#include "drivers/light_ws2812_status.h"
#include "fc/runtime_config.h"
#include "rx/rx.h"
#ifdef USE_RX_EXPRESSLRS
#include "rx/rx_spi.h"
#include "rx/expresslrs.h"
#endif
#endif

#include "statusindicator.h"

#ifdef USE_STATUS_LED_WS2812
// Colours are 0xRRGGBB, kept dim as the pixel sits next to the camera/VTX
#ifndef STATUS_LED_WS2812_ARMED
#define STATUS_LED_WS2812_ARMED     0x400000    // red
#endif
#ifndef STATUS_LED_WS2812_WARNING
#define STATUS_LED_WS2812_WARNING   0x402000    // amber
#endif
#ifndef STATUS_LED_WS2812_RX_OK
#define STATUS_LED_WS2812_RX_OK     0x003000    // green
#endif
#ifndef STATUS_LED_WS2812_RX_LOST
#define STATUS_LED_WS2812_RX_LOST   0x000040    // blue
#endif
#ifndef STATUS_LED_WS2812_BIND
#define STATUS_LED_WS2812_BIND      0x300040    // purple
#endif

// LED0 is on when armed and flashes while arming is disabled (and during init).
// When it is off, the pixel shows the receiver link instead of going dark:
//   solid red          armed
//   solid green        disarmed, link up, ready to arm
//   amber/green flash  arming disabled, link up
//   amber/blue flash   arming disabled, no link
//   purple, two short blinks and a pause   bind mode, whatever else is wrong
uint32_t statusLedWs2812Colour(bool on)
{
    if (on) {
        return ARMING_FLAG(ARMED) ? STATUS_LED_WS2812_ARMED : STATUS_LED_WS2812_WARNING;
    }
    return isRxReceivingSignal() ? STATUS_LED_WS2812_RX_OK : STATUS_LED_WS2812_RX_LOST;
}
#endif

#if defined(USE_STATUS_LED_WS2812) && defined(USE_RX_EXPRESSLRS)
// The same blinks as on an ExpressLRS receiver
static bool showBindMode(void)
{
    if (ARMING_FLAG(ARMED) || !expressLrsIsBinding()) {
        return false;
    }
    const uint32_t step = (millis() / 150) % 8;
    ws2812StatusLedWrite(step == 0 || step == 2 ? STATUS_LED_WS2812_BIND : 0);
    return true;
}
#endif

static uint32_t warningLedTimer = 0;

typedef enum {
    WARNING_LED_OFF = 0,
    WARNING_LED_ON,
    WARNING_LED_FLASH
} warningLedState_e;

static warningLedState_e warningLedState = WARNING_LED_OFF;

LOCAL_UNUSED_FUNCTION static void warningLedResetTimer(void)
{
    uint32_t now = millis();
    warningLedTimer = now + 500000;
}

void warningLedEnable(void)
{
    warningLedState = WARNING_LED_ON;
}

void warningLedDisable(void)
{
    warningLedState = WARNING_LED_OFF;
}

void warningLedFlash(void)
{
    warningLedState = WARNING_LED_FLASH;
}

void warningLedRefresh(void)
{
    switch (warningLedState) {
        case WARNING_LED_OFF:
            LED0_OFF;
            break;
        case WARNING_LED_ON:
            LED0_ON;
            break;
        case WARNING_LED_FLASH:
            LED0_TOGGLE;
            break;
    }

    uint32_t now = micros();
    warningLedTimer = now + 500000;
}

void warningLedUpdate(void)
{
#if defined(USE_STATUS_LED_WS2812) && defined(USE_RX_EXPRESSLRS)
    if (showBindMode()) {
        return;
    }
#endif

    uint32_t now = micros();

    if ((int32_t)(now - warningLedTimer) < 0) {
        return;
    }

    warningLedRefresh();
}
