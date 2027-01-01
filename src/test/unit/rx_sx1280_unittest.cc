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

// The self test of the SX1280 against a simulated chip whose wires can be cut

#include <stdint.h>
#include <string.h>

extern "C" {
    #include "platform.h"

    #include "drivers/bus_spi.h"
    #include "drivers/exti.h"
    #include "drivers/io.h"
    #include "drivers/rx/rx_spi.h"
    #include "drivers/rx/rx_sx1280.h"

    #include "rx/rx_spi.h"
    #include "rx/expresslrs_common.h"
}

#include "unittest_macros.h"
#include "gtest/gtest.h"

static const IO_t resetPin = (IO_t)1;
static const IO_t busyPin = (IO_t)2;
static const IO_t dio1Pin = (IO_t)3;

static struct {
    // Faults
    bool dead, misoErrors, resetCut, busyCut, dio1Cut, dio1High, noOscillator, noInterrupt, dcdc;
    // State
    uint32_t now, busyUntil, irqAt;
    uint8_t registers[0x1000];
    uint8_t mode;
    uint16_t irq, dio1Mask;
    bool extiEnabled, extiHasOccurred;
    bool ldo;
    int busyReads;              // BUSY reads high this often, then low
    int sequences;
} chip;

static bool clockRuns(void)
{
    return !chip.noOscillator && (!chip.dcdc || chip.ldo);
}

static void chipReset(void)
{
    memset(chip.registers, 0, sizeof(chip.registers));
    chip.registers[SX1280_REG_FIRMWARE_VERSION_MSB] = 0xB7;
    chip.registers[SX1280_REG_FIRMWARE_VERSION_MSB + 1] = 0xA9;
    chip.mode = 2;
    chip.irq = 0;
    chip.irqAt = 0;
    chip.ldo = false;
    chip.busyUntil = chip.now + 1000;
}

static bool dio1(void)
{
    return chip.dio1High || (!chip.dio1Cut && (chip.irq & chip.dio1Mask));
}

static void tick(uint32_t us)
{
    chip.now += us;
    if (chip.irqAt && chip.now >= chip.irqAt) {
        chip.irqAt = 0;
        chip.irq |= SX1280_IRQ_RX_TX_TIMEOUT;
        chip.mode = 2;
        if (chip.extiEnabled && !chip.noInterrupt && dio1()) {
            chip.extiHasOccurred = true;
        }
    }
}

static sx1280SelfTest_t run(void)
{
    chipReset();
    sx1280Init(resetPin, busyPin);
    sx1280SelfTest_t result;
    sx1280SelfTest(&result, resetPin, dio1Pin);
    return result;
}

class Sx1280SelfTest : public ::testing::Test {
protected:
    void SetUp() override { memset(&chip, 0, sizeof(chip)); chip.now = 1; }
};

TEST_F(Sx1280SelfTest, GoodChip)
{
    const sx1280SelfTest_t r = run();
    EXPECT_EQ(0xB7A9, r.firmware);
    EXPECT_EQ(0, r.spiErrors);
    EXPECT_TRUE(r.resetWorks);
    EXPECT_TRUE(r.busyHigh);
    EXPECT_TRUE(r.busyLow);
    EXPECT_TRUE(r.oscillator);
    EXPECT_TRUE(r.irqRaised);
    EXPECT_TRUE(r.dio1High);
    EXPECT_TRUE(r.dio1Low);
    EXPECT_TRUE(r.interrupt);
    EXPECT_TRUE(r.receiving);
    // Channel 2440 has a transmitter
    EXPECT_EQ(-100, r.rssiMin);
    EXPECT_EQ(-40, r.rssiMax);
}

TEST_F(Sx1280SelfTest, DeadChip)
{
    chip.dead = true;
    const sx1280SelfTest_t r = run();
    EXPECT_EQ(0xFFFF, r.firmware);
    EXPECT_EQ(SX1280_SELF_TEST_TRANSFERS, r.spiErrors);
    EXPECT_FALSE(r.resetWorks);
}

TEST_F(Sx1280SelfTest, BadMiso)
{
    chip.misoErrors = true;
    const sx1280SelfTest_t r = run();
    EXPECT_GT(r.spiErrors, 0);
}

TEST_F(Sx1280SelfTest, ResetCut)
{
    chip.resetCut = true;
    const sx1280SelfTest_t r = run();
    EXPECT_FALSE(r.resetWorks);
    EXPECT_TRUE(r.busyHigh);
    EXPECT_TRUE(r.interrupt);
}

TEST_F(Sx1280SelfTest, BusyCut)
{
    chip.busyCut = true;
    const sx1280SelfTest_t r = run();
    EXPECT_FALSE(r.busyHigh);
    EXPECT_TRUE(r.resetWorks);
}

TEST_F(Sx1280SelfTest, Dio1Cut)
{
    chip.dio1Cut = true;
    const sx1280SelfTest_t r = run();
    EXPECT_EQ(0, r.spiErrors);
    EXPECT_TRUE(r.irqRaised);
    EXPECT_FALSE(r.dio1High);
    EXPECT_TRUE(r.dio1Low);
    EXPECT_FALSE(r.interrupt);
    EXPECT_TRUE(r.receiving);
}

TEST_F(Sx1280SelfTest, Dio1StuckHigh)
{
    chip.dio1High = true;
    const sx1280SelfTest_t r = run();
    EXPECT_TRUE(r.dio1High);
    EXPECT_FALSE(r.dio1Low);
    EXPECT_FALSE(r.interrupt);
}

TEST_F(Sx1280SelfTest, NoOscillator)
{
    chip.noOscillator = true;
    const sx1280SelfTest_t r = run();
    EXPECT_EQ(0, r.spiErrors);
    EXPECT_FALSE(r.oscillator);
    EXPECT_FALSE(r.receiving);
    EXPECT_FALSE(r.irqRaised);
}

TEST_F(Sx1280SelfTest, NeedsLdoCommand)
{
    chip.dcdc = true;
    const sx1280SelfTest_t r = run();
    EXPECT_FALSE(r.oscillatorDefault);
    EXPECT_TRUE(r.oscillator);
    EXPECT_TRUE(r.interrupt);
    EXPECT_TRUE(r.receiving);
}

TEST_F(Sx1280SelfTest, InitSelectsLdo)
{
    chip.dcdc = true;
    chipReset();
    sx1280Init(resetPin, busyPin);
    EXPECT_TRUE(chip.ldo);
}

TEST_F(Sx1280SelfTest, InterruptMissed)
{
    chip.noInterrupt = true;
    const sx1280SelfTest_t r = run();
    EXPECT_TRUE(r.dio1High);
    EXPECT_TRUE(r.dio1Low);
    EXPECT_FALSE(r.interrupt);
}

// BUSY goes low after it was read and before its interrupt is on: no edge follows, so waiting would be for ever
TEST_F(Sx1280SelfTest, BusyEndsJustBeforeItsInterruptIsOn)
{
    chipReset();
    sx1280Init(resetPin, busyPin);
    chip.sequences = 0;
    chip.busyReads = 1;
    sx1280ISR();
    EXPECT_EQ(1, chip.sequences);
}

// STUBS

extern "C" {
    static extDevice_t device;

    uint32_t micros(void) { tick(1); return chip.now; }
    void delay(uint32_t ms) { tick(ms * 1000); }
    void delayMicroseconds(uint32_t us) { tick(us); }

    bool IORead(IO_t io)
    {
        if (io == busyPin) {
            if (chip.busyReads) {
                chip.busyReads--;
                return true;
            }
            return !chip.busyCut && chip.now < chip.busyUntil;
        }
        return io == dio1Pin && dio1();
    }
    void IOInit(IO_t , resourceOwner_e , uint8_t ) {}
    void IOConfigGPIO(IO_t , ioConfig_t ) {}
    void IOHi(IO_t ) {}
    void IOLo(IO_t io)
    {
        if (io == resetPin && !chip.resetCut) {
            chipReset();
        }
    }

    void EXTIHandlerInit(extiCallbackRec_t *, extiHandlerCallback *) {}
    void EXTIConfig(IO_t , extiCallbackRec_t *, int , ioConfig_t , extiTrigger_t ) {}
    void EXTIEnable(IO_t ) {}
    void EXTIDisable(IO_t io) { if (io == dio1Pin) { chip.extiEnabled = false; } }

    extDevice_t *rxSpiGetDevice(void) { return &device; }
    bool rxSpiExtiConfigured(void) { return true; }
    void rxSpiSetNormalSpeedMhz(uint32_t ) {}
    void rxSpiNormalSpeed(void) {}
    void rxSpiStartupSpeed(void) {}
    void rxSpiEnableExti(void) { chip.extiEnabled = true; }
    void rxSpiResetExti(void) { chip.extiHasOccurred = false; }
    bool rxSpiPollExti(void) { return chip.extiHasOccurred; }
    timeUs_t rxSpiGetLastExtiTimeUs(void) { return 0; }
    void spiSequence(const extDevice_t *, busSegment_t *) { chip.sequences++; }

    void rxSpiTransferCommandMulti(uint8_t *data, uint8_t length)
    {
        static uint32_t transfers;
        const uint16_t address = (data[1] << 8) | data[2];
        const uint8_t command = data[0];

        tick(5);
        if (chip.dead) {
            memset(data, 0xFF, length);
            return;
        }

        switch (command) {
        case SX1280_RADIO_WRITE_REGISTER:
            memcpy(&chip.registers[address], data + 3, length - 3);
            break;
        case SX1280_RADIO_READ_REGISTER:
            memcpy(data + 4, &chip.registers[address], length - 4);
            if (chip.misoErrors && (++transfers % 7) == 0) {
                data[4] ^= 0x10;
            }
            break;
        case SX1280_RADIO_GET_STATUS:
            data[0] = chip.mode << 5;
            break;
        case SX1280_RADIO_SET_STANDBY:
            chip.mode = data[1] && clockRuns() ? 3 : 2;
            chip.irqAt = 0;
            chip.busyUntil = chip.now + 40;
            break;
        case SX1280_RADIO_SET_RX:
            chip.busyUntil = chip.now + 40;
            if (clockRuns()) {
                chip.mode = 5;
                const uint16_t count = (data[2] << 8) | data[3];
                chip.irqAt = count == 0xFFFF ? 0 : chip.now + count * 1000;
            }
            break;
        case SX1280_RADIO_SET_REGULATORMODE:
            // Ignored in any other mode
            if (chip.mode == 2) {
                chip.ldo = !data[1];
            }
            break;
        case SX1280_RADIO_SET_RFFREQUENCY: {
            const uint32_t reg = (data[1] << 16) | (data[2] << 8) | data[3];
            chip.registers[0] = (uint32_t)(reg * SX1280_FREQ_STEP / 1e6 + 0.5) == 2440 ? 80 : 200;
            break;
        }
        case SX1280_RADIO_GET_RSSIINST:
            data[2] = chip.registers[0];
            break;
        case SX1280_RADIO_SET_DIOIRQPARAMS:
            chip.dio1Mask = (data[3] << 8) | data[4];
            break;
        case SX1280_RADIO_GET_IRQSTATUS:
            data[2] = chip.irq >> 8;
            data[3] = chip.irq;
            break;
        case SX1280_RADIO_CLR_IRQSTATUS:
            chip.irq &= ~((data[1] << 8) | data[2]);
            break;
        }
    }
    void rxSpiWriteCommand(uint8_t command, uint8_t value)
    {
        uint8_t data[2] = { command, value };
        rxSpiTransferCommandMulti(data, sizeof(data));
    }

    bool expressLrsIsFhssReq(void) { return false; }
    void expressLrsDoTelem(void) {}
    bool expressLrsTelemRespReq(void) { return false; }
    void expressLrsSetRfPacketStatus(rx_spi_received_e ) {}
    uint32_t expressLrsGetCurrentFreq(void) { return 0; }
    volatile uint8_t *expressLrsGetRxBuffer(void) { return NULL; }
    volatile uint8_t *expressLrsGetTelemetryBuffer(void) { return NULL; }
    volatile uint8_t *expressLrsGetPayloadBuffer(void) { return NULL; }
    rx_spi_received_e processRFPacket(volatile uint8_t *, uint32_t ) { return RX_SPI_RECEIVED_NONE; }
}
