/*
 * This file is part of GIGFLIGHT and is derived from GPLv3-or-later software.
 *
 * GIGFLIGHT is free software. You can redistribute this software and/or modify
 * this software under the terms of the GNU General Public License as published
 * by the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version. See <http://www.gnu.org/licenses/>.
 */

#include <string.h>

extern "C" {
    #include "platform.h"

    #include "config/feature.h"
    #include "fc/board_setup.h"
    #include "fc/rc_controls.h"
    #include "fc/rc_modes.h"
    #include "pg/pg.h"
    #include "pg/pg_ids.h"
    #include "pg/rx_spi.h"
    #include "pg/rx_spi_expresslrs.h"
    #include "rx/rx_spi.h"

    PG_REGISTER_ARRAY(modeActivationCondition_t, MAX_MODE_ACTIVATION_CONDITION_COUNT, modeActivationConditions, PG_MODE_ACTIVATION_PROFILE, 3);
    PG_REGISTER(rxSpiConfig_t, rxSpiConfig, PG_RX_SPI_CONFIG, 0);
    PG_REGISTER(rxExpressLrsSpiConfig_t, rxExpressLrsSpiConfig, PG_RX_EXPRESSLRS_SPI_CONFIG, 0);

    static bool builtIn;
    static bool sticksArm;
    bool featureIsEnabled(const uint32_t mask) { return builtIn && (mask & FEATURE_RX_SPI); }
    bool isUsingSticksForArming(void) { return sticksArm; }
}

#include "gtest/gtest.h"

class BoardSetup : public ::testing::Test {
protected:
    void SetUp() override {
        pgResetAll();
        builtIn = true;
        sticksArm = false;
        rxSpiConfigMutable()->rx_spi_protocol = RX_SPI_EXPRESSLRS;
    }
    void armSwitch(void) {
        modeActivationConditionsMutable(3)->modeId = BOXARM;
        modeActivationConditionsMutable(3)->range.startStep = 32;
        modeActivationConditionsMutable(3)->range.endStep = 48;
    }
};

TEST_F(BoardSetup, NewBoardMissesEverything)
{
    EXPECT_EQ(SETUP_ORIENTATION | SETUP_PROPS | SETUP_ARM_SWITCH | SETUP_BINDING, boardSetupMissing());
}

TEST_F(BoardSetup, EachStepClearsItsOwn)
{
    boardSetupMutable()->checked = SETUP_ORIENTATION;
    EXPECT_EQ(SETUP_PROPS | SETUP_ARM_SWITCH | SETUP_BINDING, boardSetupMissing());
    armSwitch();
    EXPECT_EQ(SETUP_PROPS | SETUP_BINDING, boardSetupMissing());
    rxExpressLrsSpiConfigMutable()->UID[5] = 7;
    EXPECT_EQ(SETUP_PROPS, boardSetupMissing());
    boardSetupMutable()->checked = SETUP_CHECKS;
    EXPECT_EQ(0, boardSetupMissing());
}

TEST_F(BoardSetup, AnEmptyRangeIsNoArmSwitch)
{
    // Unused conditions have mode 0, which is also the arm mode.
    ASSERT_EQ(0, BOXARM);
    armSwitch();
    modeActivationConditionsMutable(3)->range.endStep = 32;
    EXPECT_TRUE(boardSetupMissing() & SETUP_ARM_SWITCH);
    sticksArm = true;
    EXPECT_FALSE(boardSetupMissing() & SETUP_ARM_SWITCH);
}

TEST_F(BoardSetup, AnotherReceiverNeedsNoBinding)
{
    builtIn = false;
    EXPECT_FALSE(boardSetupMissing() & SETUP_BINDING);
}

TEST_F(BoardSetup, AnUpdateDoesNotGroundAnAircraftThatFlies)
{
    boardSetupMigrate();
    EXPECT_EQ(0, boardSetup()->checked);
    armSwitch();
    rxExpressLrsSpiConfigMutable()->UID[5] = 7;
    boardSetupMigrate();
    EXPECT_EQ(0, boardSetupMissing());
}
