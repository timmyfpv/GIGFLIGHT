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

#include "platform.h"

#ifdef USE_STATUS_LED_WS2812

#include "common/utils.h"

#include "drivers/io.h"
#include "drivers/io_impl.h"
#include "drivers/light_ws2812_status.h"
#include "drivers/time.h"

#include "hardware/clocks.h"
#include "hardware/pio.h"

// A single pixel needs no DMA: one word goes straight into the TX FIFO.
// The LED strip uses PIO_LEDSTRIP_INDEX, so default to the PIO UART block.
#ifndef PIO_STATUS_LED_INDEX
#define PIO_STATUS_LED_INDEX PIO_UART_INDEX
#endif

#define WS2812_STATUS_CARRIER_HZ 800000
// WS2812B latches after the line is low for > 280 us
#define WS2812_STATUS_RESET_US   300

#define WS2812_T1 3
#define WS2812_T2 3
#define WS2812_T3 4

static const uint16_t ws2812_status_program_instructions[] = {
            //     .wrap_target
    0x6321, //  0: out    x, 1            side 0 [3]
    0x1223, //  1: jmp    !x, 3           side 1 [2]
    0x1200, //  2: jmp    0               side 1 [2]
    0xa242, //  3: nop                    side 0 [2]
            //     .wrap
};

static const struct pio_program ws2812_status_program = {
    .instructions = ws2812_status_program_instructions,
    .length = ARRAYLEN(ws2812_status_program_instructions),
    .origin = -1,
    .pio_version = 0,
    .used_gpio_ranges = 0x0
};

static PIO statusPio;
static int statusSm = -1;
static uint32_t shownColour;
static timeUs_t lastWriteUs;

bool ws2812StatusLedInit(IO_t io)
{
    if (!io) {
        return false;
    }

    const PIO pio = PIO_INSTANCE(PIO_STATUS_LED_INDEX);
    const int pin = IO_Pin(io);

    // The block's GPIO window may already be set by another user of this PIO
    const int pinOffset = pin - (int)pio_get_gpio_base(pio);
    if (pinOffset < 0 || pinOffset >= 32) {
        return false;
    }

    if (!pio_can_add_program(pio, &ws2812_status_program)) {
        return false;
    }
    const int sm = pio_claim_unused_sm(pio, false);
    if (sm < 0) {
        return false;
    }
    const uint offset = pio_add_program(pio, &ws2812_status_program);

    pio_gpio_init(pio, pin);
    pio_sm_set_consecutive_pindirs(pio, sm, pin, 1, true);

    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, offset, offset + ARRAYLEN(ws2812_status_program_instructions) - 1);
    sm_config_set_sideset(&c, 1, false, false);
    sm_config_set_sideset_pins(&c, pin);
    sm_config_set_out_shift(&c, false, true, 24);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    const int cyclesPerBit = WS2812_T1 + WS2812_T2 + WS2812_T3;
    sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / ((float)WS2812_STATUS_CARRIER_HZ * cyclesPerBit));
    pio_sm_init(pio, sm, offset, &c);
    pio_sm_set_enabled(pio, sm, true);

    statusPio = pio;
    statusSm = sm;

    // Start dark; the pixel powers up in an undefined state
    shownColour = ~0u;
    lastWriteUs = micros() - WS2812_STATUS_RESET_US;
    ws2812StatusLedWrite(0);

    return true;
}

void ws2812StatusLedWrite(uint32_t rgb)
{
    if (statusSm < 0 || rgb == shownColour) {
        return;
    }

    // Too soon after the last frame to latch, or FIFO busy: the caller sets the
    // colour again on its next update, so the change is delayed rather than lost.
    const timeUs_t now = micros();
    if (cmpTimeUs(now, lastWriteUs) < WS2812_STATUS_RESET_US || pio_sm_is_tx_fifo_full(statusPio, statusSm)) {
        return;
    }

    const uint8_t r = (rgb >> 16) & 0xff;
    const uint8_t g = (rgb >> 8) & 0xff;
    const uint8_t b = rgb & 0xff;

    // WS2812 takes GRB, MSB first, from the top 24 bits of the word
    pio_sm_put(statusPio, statusSm, ((uint32_t)g << 24) | ((uint32_t)r << 16) | ((uint32_t)b << 8));

    shownColour = rgb;
    lastWriteUs = now;
}

#endif // USE_STATUS_LED_WS2812
