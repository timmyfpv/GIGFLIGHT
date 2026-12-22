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

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "platform.h"

#ifdef USE_LED_STRIP

#include "common/color.h"
#include "common/maths.h"

#include "drivers/dma.h"
#include "platform/dma.h"
#include "drivers/io.h"
#include "drivers/time.h"
#include "drivers/light_ws2811strip.h"
#include "drivers/nvic.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"

#define WS2812_WRAP_TARGET 0
#define WS2812_WRAP 3
#define WS2812_PIO_VERSION 0

#define WS2812_T1 3
#define WS2812_T2 3
#define WS2812_T3 4

#define WS2811_LED_STRIP_BUFFER_SIZE WS2811_LED_STRIP_LENGTH

static IO_t ledStripIO = IO_NONE;
static ioTag_t ledStripIoTag = IO_TAG_NONE;
static ledStripFormatRGB_e ledStripFormat = LED_GRB; // Default format is RGB

// DMA channel
static uint8_t dma_chan;

#ifdef LED_STRIP_MIRROR3_PIN
#include "io/ledstrip.h"
#endif

// Each output has a PIO state machine and a DMA channel. All start together.
// The primary output takes one state machine, leaving three in the PIO block.
#define LED_STRIP_MIRROR_MAX 3

#ifndef LED_STRIP_MIRROR1_PIN
#define LED_STRIP_MIRROR1_PIN NONE
#endif
#ifndef LED_STRIP_MIRROR2_PIN
#define LED_STRIP_MIRROR2_PIN NONE
#endif
#ifndef LED_STRIP_MIRROR3_PIN
#define LED_STRIP_MIRROR3_PIN NONE
#endif

static const ioTag_t ledStripMirrorIoTags[LED_STRIP_MIRROR_MAX] = {
    IO_TAG(LED_STRIP_MIRROR1_PIN),
    IO_TAG(LED_STRIP_MIRROR2_PIN),
    IO_TAG(LED_STRIP_MIRROR3_PIN),
};

static uint8_t mirrorDmaChans[LED_STRIP_MIRROR_MAX];
static uint8_t mirrorCount;
static uint32_t ledStripDmaMask;

// Buffer to hold the LED color data
static uint32_t led_data[WS2811_LED_STRIP_BUFFER_SIZE];
#ifdef USE_GIGFLIGHT_LED_LANES
static uint8_t mirrorLane[LED_STRIP_MIRROR_MAX];
static uint8_t laneMask;
static uint32_t laneBuffer[4][WS2811_LED_STRIP_BUFFER_SIZE];
uint8_t ledLaneMask(void) { return laneMask; }
#endif

static timeUs_t ledStripCompletedTime = 0;

static const uint16_t ws2812_program_instructions[] = {
            //     .wrap_target
    0x6321, //  0: out    x, 1            side 0 [3]
    0x1223, //  1: jmp    !x, 3           side 1 [2]
    0x1200, //  2: jmp    0               side 1 [2]
    0xa242, //  3: nop                    side 0 [2]
            //     .wrap
};

static const struct pio_program ws2812_program = {
    .instructions = ws2812_program_instructions,
    .length = ARRAYLEN(ws2812_program_instructions),
    .origin = -1,
    .pio_version = WS2812_PIO_VERSION,
    .used_gpio_ranges = 0x0
};

static inline pio_sm_config ws2812_program_get_default_config(uint offset)
{
    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, offset + WS2812_WRAP_TARGET, offset + WS2812_WRAP);
    sm_config_set_sideset(&c, 1, false, false);
    return c;
}

static inline void ws2812_program_init(PIO pio, uint sm, uint offset, uint pin, float freq, bool rgbw)
{
    pio_gpio_init(pio, pin);
    pio_sm_set_consecutive_pindirs(pio, sm, pin, 1, true);
    pio_sm_config c = ws2812_program_get_default_config(offset);
    sm_config_set_sideset_pins(&c, pin);
    sm_config_set_out_shift(&c, false, true, rgbw ? 32 : 24); // when should we pull from the fifo
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    int cycles_per_bit = WS2812_T1 + WS2812_T2 + WS2812_T3;
    float div = clock_get_hz(clk_sys) / (freq * cycles_per_bit);
    sm_config_set_clkdiv(&c, div);
    pio_sm_init(pio, sm, offset, &c);
    pio_sm_set_enabled(pio, sm, true);
}

static inline uint32_t urgb_u32(uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint32_t) (b) << 8) | ((uint32_t) (g) << 16) | ((uint32_t) (r) << 24);
}

static inline uint32_t ugrb_u32(uint8_t g, uint8_t r, uint8_t b)
{
    return ((uint32_t) (b) << 8) | ((uint32_t) (r) << 16) | ((uint32_t) (g) << 24);
}

static inline uint32_t urgbw_u32(uint8_t r, uint8_t g, uint8_t b, uint8_t w)
{
    return ((uint32_t) (b) << 8) | ((uint32_t) (r) << 16) | ((uint32_t) (g) << 24) | ((uint32_t) (w));
}

static FAST_IRQ_HANDLER void ws2811LedStripDmaHandler(dmaChannelDescriptor_t* descriptor)
{
    UNUSED(descriptor);
    ws2811LedDataTransferInProgress = false;
    ledStripCompletedTime = micros();
}

void ws2811LedStripInit(ioTag_t ioTag, ledStripFormatRGB_e ledFormat)
{
    ledStripFormat = ledFormat; // Store the format globally
    memset(led_data, 0, sizeof(led_data));
    ledStripIoTag = ioTag;
}

// Claim a state machine and DMA channel to drive one output pin from led_data
static dmaIdentifier_e ws2811LedStripOutputInit(PIO pio, uint offset, ioTag_t ioTag, uint8_t resourceIndex)
{
    IO_t io = IOGetByTag(ioTag);
    if (!IOIsFreeOrPreinit(io)) {
        return DMA_NONE;
    }

    int pio_sm = pio_claim_unused_sm(pio, false);
    if (pio_sm < 0) {
        return DMA_NONE;
    }

    const dmaIdentifier_e dma_id = dmaGetFreeIdentifier();
    if (dma_id == DMA_NONE || !dmaAllocate(dma_id, OWNER_LED_STRIP, resourceIndex)) {
        pio_sm_unclaim(pio, pio_sm);
        return DMA_NONE;
    }

    ws2812_program_init(pio, pio_sm, offset, DEFIO_TAG_PIN(ioTag), WS2811_CARRIER_HZ, ledStripFormat == LED_GRBW);
    pio_sm_set_enabled(pio, pio_sm, true);

    // --- DMA Configuration ---
    const uint8_t chan = DMA_IDENTIFIER_TO_CHANNEL(dma_id);
    dma_channel_config c = dma_channel_get_default_config(chan);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    channel_config_set_dreq(&c, pio_get_dreq(pio, pio_sm, true));

    dma_channel_configure(
        chan,
        &c,
        &pio->txf[pio_sm],             // Write address (PIO TX FIFO)
        NULL,                          // Read address (set later)
        WS2811_LED_STRIP_BUFFER_SIZE,  // Number of transfers
        false                          // Don't start immediately
    );

    IOInit(io, OWNER_LED_STRIP, resourceIndex);
    IOConfigGPIO(io, IOCFG_OUT_PP);

    return dma_id;
}

bool ws2811LedStripHardwareInit(void)
{
    if (!ledStripIoTag) {
        return false;
    }

    if (!IOIsFreeOrPreinit(IOGetByTag(ledStripIoTag))) {
        return false;
    }

    // This will find a free pio and state machine for our program and load it for us
    // TODO somehow configure which PIO block to use for LED STRIP? pio2 for now.
    const PIO pio = PIO_INSTANCE(PIO_LEDSTRIP_INDEX);

    // All outputs share the PIO block, so they must share its GPIO window
    int pinIndex = DEFIO_TAG_PIN(ledStripIoTag);
    if (pinIndex >= 32) {
        pio_set_gpio_base(pio, 16);
    }
    if (!pio_can_add_program(pio, &ws2812_program)) {
        return false;
    }
    int offset = pio_add_program(pio, &ws2812_program);

    const dmaIdentifier_e dma_id = ws2811LedStripOutputInit(pio, offset, ledStripIoTag, 0);
    if (dma_id == DMA_NONE) {
        return false;
    }
    dma_chan = DMA_IDENTIFIER_TO_CHANNEL(dma_id);
    ledStripDmaMask = 1u << dma_chan;

    // --- Interrupt Configuration ---
    // Only the primary channel signals completion; the mirrors run in lock step with it.
    dmaSetHandler(dma_id, ws2811LedStripDmaHandler, NVIC_PRIO_WS2811_DMA, 0);

    mirrorCount = 0;
#ifdef USE_GIGFLIGHT_LED_LANES
    laneMask = 1;
#endif
    for (unsigned i = 0; i < LED_STRIP_MIRROR_MAX; i++) {
        const ioTag_t mirrorTag = ledStripMirrorIoTags[i];
        if (!mirrorTag || (DEFIO_TAG_PIN(mirrorTag) >= 32) != (pinIndex >= 32)) {
            continue;
        }
        const dmaIdentifier_e mirrorDmaId = ws2811LedStripOutputInit(pio, offset, mirrorTag, RESOURCE_INDEX(i + 1));
        if (mirrorDmaId != DMA_NONE) {
            mirrorDmaChans[mirrorCount] = DMA_IDENTIFIER_TO_CHANNEL(mirrorDmaId);
            ledStripDmaMask |= 1u << mirrorDmaChans[mirrorCount];
#ifdef USE_GIGFLIGHT_LED_LANES
            // Keep connector numbers stable when a pin or DMA channel is unavailable.
            mirrorLane[mirrorCount] = i + 1;
            laneMask |= 1u << (i + 1);
#endif
            mirrorCount++;
        }
    }

    ledStripIO = IOGetByTag(ledStripIoTag);
    return true;
}

static const uint32_t *laneSource(unsigned index)
{
#ifdef USE_GIGFLIGHT_LED_LANES
    const uint8_t *cfg = ledLanes()->lane[index];
    const unsigned start = cfg[LANE_START];
    const unsigned count = cfg[LANE_LENGTH];
    const unsigned gain = MIN(cfg[LANE_BRIGHTNESS], 100);
    uint32_t *out = laneBuffer[index];
    if (!ledLanesEnabled() || cfg[LANE_MODE] >= LANE_OFF || start + count > WS2811_LED_STRIP_BUFFER_SIZE) {
        memset(out, 0, sizeof(laneBuffer[index]));
        return out;
    }
    if (cfg[LANE_MODE] == LANE_SOLID) {
        const unsigned scale = gain * MIN(ledStripConfig()->ledstrip_brightness, 100);
        const uint8_t r = cfg[LANE_RED] * scale / 10000;
        const uint8_t g = cfg[LANE_GREEN] * scale / 10000;
        const uint8_t b = cfg[LANE_BLUE] * scale / 10000;
        const uint32_t pixel = ledStripFormat == LED_RGB ? urgb_u32(r, g, b)
            : ledStripFormat == LED_GRBW ? urgbw_u32(r, g, b, MIN(r, MIN(g, b))) : ugrb_u32(g, r, b);
        for (unsigned i = 0; i < count; i++) {
            out[i] = pixel;
        }
    } else {
        if (gain == 100 && count == WS2811_LED_STRIP_BUFFER_SIZE) {
            return led_data;
        }
        for (unsigned i = 0; i < count; i++) {
            const uint32_t pixel = led_data[start + i];
            uint32_t scaled = 0;
            for (unsigned shift = 0; shift < 32; shift += 8) {
                scaled |= (((pixel >> shift) & 255u) * gain / 100u) << shift;
            }
            out[i] = scaled;
        }
    }
    memset(out + count, 0, (WS2811_LED_STRIP_BUFFER_SIZE - count) * sizeof(*out));
    return out;
#else
    UNUSED(index);
    return led_data;
#endif
}

void ws2811LedStripStartTransfer(void)
{
    if (!ledStripIO) {
        ws2811LedDataTransferInProgress = false;
        return; // Not initialized
    }

    // guard to ensure we don't start a transfer before a reset period has elapsed.
    if (ABS(cmpTimeUs(ledStripCompletedTime, micros())) < 50) {
        ws2811LedDataTransferInProgress = false;
        return; // Not initialized
    }

    // Set the read address to the led_data buffer
    dma_channel_set_read_addr(dma_chan, laneSource(0), false);
    dma_channel_set_trans_count(dma_chan, WS2811_LED_STRIP_BUFFER_SIZE, false);
    for (unsigned i = 0; i < mirrorCount; i++) {
#ifdef USE_GIGFLIGHT_LED_LANES
        dma_channel_set_read_addr(mirrorDmaChans[i], laneSource(mirrorLane[i]), false);
#else
        dma_channel_set_read_addr(mirrorDmaChans[i], led_data, false);
#endif
        dma_channel_set_trans_count(mirrorDmaChans[i], WS2811_LED_STRIP_BUFFER_SIZE, false);
    }
    // Start the DMA transfer(s)
    dma_start_channel_mask(ledStripDmaMask);
}

void ws2811LedStripUpdateTransferBuffer(const rgbColor24bpp_t *color, unsigned ledIndex)
{
    if (ledIndex >= WS2811_LED_STRIP_LENGTH) {
        return; // Index out of bounds
    }

    // FIFO buffer for PIO is 32 bits wide, but we use 24 bits for RGB or 32 bits for GRBW
    // the PIO pulls data from the buffer bit by bit.
    const uint8_t bufferIndex = ledIndex;
    switch(ledStripFormat) {
    case LED_RGB: // WS2811 drivers use RGB format
        led_data[bufferIndex] = urgb_u32(color->rgb.r, color->rgb.g, color->rgb.b);
        break;

    case LED_GRBW: // SK6812 drivers use GRBW format
        // Reconstruct white channel from RGB, making the intensity a bit nonlinear, but that's fine for this use case
        {
            uint8_t white = MIN(MIN(color->rgb.r, color->rgb.g), color->rgb.b);
            led_data[bufferIndex] = urgbw_u32(color->rgb.r, color->rgb.g, color->rgb.b, white);
        }
        break;
    case LED_GRB: // WS2812 drivers use GRB format
    default:
        led_data[bufferIndex] = ugrb_u32(color->rgb.g, color->rgb.r, color->rgb.b);
        break;
    }
}
#endif
