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
#include <string.h>
#include "drivers/exti.h"
#include "common/utils.h"
#include "drivers/io_impl.h"

#include "hardware/gpio.h"
#include "hardware/irq.h"

#include "exti_pico.h"

#define EXTI_ALL_EVENTS (GPIO_IRQ_LEVEL_LOW | GPIO_IRQ_LEVEL_HIGH | GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE)

typedef struct {
    extiCallbackRec_t* handler;
} extiChannelRec_t;

static extiChannelRec_t extiChannelRecs[DEFIO_USED_COUNT];
static uint32_t extiEventMask[DEFIO_USED_COUNT];

void EXTIConfig(IO_t io, extiCallbackRec_t *cb, int irqPriority, ioConfig_t config, extiTrigger_t trigger)
{
    if (!io) {
        return;
    }

    uint32_t gpio = IO_Pin(io);

    UNUSED(config); // TODO consider pullup/pulldown etc. Needs fixing first in platform.h

#ifdef USE_MULTICORE
    // All EXTIs on a core share IO_IRQ_BANK0, so there is one priority per core.
    // On core 1 (which only takes the pins its owner enables there) use the requested
    // priority, so that ATOMIC_BLOCK(<that priority>) masks these EXTIs as it does on
    // other platforms. Core 0 keeps the SDK default, as in single core builds.
    if (get_core_num() != 0) {
        irq_set_priority(IO_IRQ_BANK0, irqPriority);
    }
#else
    UNUSED(irqPriority); // Just stick with default GPIO irq priority for now
#endif

    // Ensure the GPIO is initialised and not being used for some other function
    gpio_init(gpio);

    extiChannelRec_t *rec = &extiChannelRecs[gpio];
    rec->handler = cb;

    switch(trigger) {
    case BETAFLIGHT_EXTI_TRIGGER_RISING:
    default:
        extiEventMask[gpio] = GPIO_IRQ_EDGE_RISE;
        break;

    case BETAFLIGHT_EXTI_TRIGGER_FALLING:
        extiEventMask[gpio] = GPIO_IRQ_EDGE_FALL;
        break;

    case BETAFLIGHT_EXTI_TRIGGER_BOTH:
        extiEventMask[gpio] = GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL;
        break;
    }
}

void EXTIRelease(IO_t io)
{
    if (!io) {
        return;
    }

    EXTIDisable(io);
    extiChannelRec_t *rec = &extiChannelRecs[IO_Pin(io)];
    rec->handler = NULL;
}

static void EXTI_IRQHandler(uint gpio, uint32_t event_mask)
{
    // Acknowledge first: an edge that comes while the handler runs has to raise the next interrupt
    gpio_acknowledge_irq(gpio, event_mask);

    // Call the registered handler for this GPIO
    if (extiChannelRecs[gpio].handler) {
        extiChannelRecs[gpio].handler->fn(extiChannelRecs[gpio].handler);
    }
}

void EXTIInitCurrentCore(void)
{
    // Register the shared handler for GPIO interrupts (per core in the SDK)
    gpio_set_irq_callback(EXTI_IRQHandler);

    // Enable the interrupt
    irq_set_enabled(IO_IRQ_BANK0, true);
}

void EXTIInit(void)
{
    // Clear all the callbacks
    memset(extiChannelRecs, 0, sizeof(extiChannelRecs));

    EXTIInitCurrentCore();
}

void EXTIHandlerInit(extiCallbackRec_t *self, extiHandlerCallback *fn)
{
    self->fn = fn;
}

void EXTIEnable(IO_t io)
{
    if (!io) {
        return;
    }

    gpio_set_irq_enabled(IO_Pin(io), extiEventMask[IO_Pin(io)], true);
}

void EXTIDisable(IO_t io)
{
    if (!io) {
        return;
    }

    // Names the events to switch off. With 0 the interrupt stays on
    gpio_set_irq_enabled(IO_Pin(io), EXTI_ALL_EVENTS, false);
}
