/*
 * This file is part of Cleanflight.
 *
 * Cleanflight is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Cleanflight is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Cleanflight.  If not, see <http://www.gnu.org/licenses/>.
 */

// GPIO interrupts of the RP2350. The pin registers below follow the pico-sdk: switching off
// only switches off the events that are named, and both forget older edges of those events

#include <stdint.h>
#include <string.h>

extern "C" {
    #include "platform.h"

    #include "drivers/exti.h"
    #include "drivers/io.h"

    #include "hardware/gpio.h"

    void EXTIInit(void);
}

#include "unittest_macros.h"
#include "gtest/gtest.h"

static const IO_t pin = (IO_t)1;
static uint32_t enabled, latched;
static gpio_irq_callback_t callback;
static int calls;
static bool edgeInHandler;
static extiCallbackRec_t rec;

static void edge(uint32_t event)
{
    latched |= event;
}

// The processor takes what is latched and enabled
static void interrupts(void)
{
    for (int i = 0; i < 10 && (latched & enabled); i++) {
        callback(1, latched & enabled);
    }
}

static void handler(extiCallbackRec_t *)
{
    calls++;
    if (edgeInHandler) {
        edgeInHandler = false;
        edge(GPIO_IRQ_EDGE_FALL);
    }
}

class ExtiPico : public ::testing::Test {
protected:
    void SetUp() override
    {
        enabled = latched = 0;
        calls = 0;
        edgeInHandler = false;
        EXTIInit();
        EXTIHandlerInit(&rec, handler);
        EXTIConfig(pin, &rec, 0, IOCFG_IN_FLOATING, BETAFLIGHT_EXTI_TRIGGER_FALLING);
    }
};

TEST_F(ExtiPico, Calls)
{
    EXTIEnable(pin);
    edge(GPIO_IRQ_EDGE_FALL);
    interrupts();
    EXPECT_EQ(1, calls);
    edge(GPIO_IRQ_EDGE_RISE);
    interrupts();
    EXPECT_EQ(1, calls);
}

TEST_F(ExtiPico, DisableStopsIt)
{
    EXTIEnable(pin);
    EXTIDisable(pin);
    edge(GPIO_IRQ_EDGE_FALL);
    interrupts();
    EXPECT_EQ(0, calls);
}

TEST_F(ExtiPico, EnableForgetsOlderEdges)
{
    edge(GPIO_IRQ_EDGE_FALL);
    EXTIEnable(pin);
    interrupts();
    EXPECT_EQ(0, calls);
}

TEST_F(ExtiPico, EdgeDuringHandlerIsNotLost)
{
    EXTIEnable(pin);
    edgeInHandler = true;
    edge(GPIO_IRQ_EDGE_FALL);
    interrupts();
    EXPECT_EQ(2, calls);
}

// STUBS

extern "C" {
    uint16_t IO_Pin(IO_t ) { return 1; }

    void gpio_init(uint ) {}
    void gpio_acknowledge_irq(uint , uint32_t events) { latched &= ~events; }
    void gpio_set_irq_enabled(uint , uint32_t events, bool enable)
    {
        latched &= ~events;
        if (enable) {
            enabled |= events;
        } else {
            enabled &= ~events;
        }
    }
    void gpio_set_irq_callback(gpio_irq_callback_t cb) { callback = cb; }
    void irq_set_enabled(unsigned int , bool ) {}
}
