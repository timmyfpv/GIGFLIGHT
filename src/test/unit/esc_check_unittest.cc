/*
 * This file is part of GIGFLIGHT and is derived from GPLv3-or-later software.
 *
 * GIGFLIGHT is free software. You can redistribute this software and/or modify
 * this software under the terms of the GNU General Public License as published
 * by the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version. See <http://www.gnu.org/licenses/>.
 */

#include <string>
#include <vector>

extern "C" {
    #include "platform.h"

    #include "drivers/dshot.h"
    #include "drivers/dshot_command.h"
    #include "drivers/motor.h"
    #include "fc/esc_check.h"
    #include "fc/runtime_config.h"
    #include "flight/mixer.h"
    #include "pg/motor.h"
    #include "sensors/battery.h"

    PG_REGISTER(motorConfig_t, motorConfig, PG_MOTOR_CONFIG, 0);
    uint8_t armingFlags;
    dshotTelemetryState_t dshotTelemetryState;
    bool useDshotTelemetry = true;

    static bool turning;
    static batteryState_e battery = BATTERY_NOT_PRESENT;
    batteryState_e getBatteryState(void) { return battery; }
    static std::vector<int> commands;
    uint8_t getMotorCount(void) { return 4; }
    bool isMotorProtocolDshot(void) { return true; }
    bool areMotorsRunning(void) { return turning; }
    bool dshotStreamingCommandsAreEnabled(void) { return true; }
    void dshotCommandWrite(uint8_t, uint8_t, uint8_t command, dshotCommandType_e) { commands.push_back(command); }
}

#include "gtest/gtest.h"

static timeUs_t now = 1000000;

class EscCheck : public ::testing::Test {
protected:
    void SetUp() override {
        armingFlags = 0;
        turning = false;
        battery = BATTERY_NOT_PRESENT;
        motorConfigMutable()->dev.useDshotEdt = 0;
        now += 100000000;
        memset(&dshotTelemetryState, 0, sizeof(dshotTelemetryState));
        escCheckUpdate(now); // whatever was known is too old now
        now += 100000000;
        commands.clear();
    }
    void say(int motor, uint8_t what) {
        dshotTelemetryState.motorState[motor].telemetryData[DSHOT_TELEMETRY_TYPE_DEBUG1] = what;
        dshotTelemetryState.motorState[motor].telemetryTypes |= 1 << DSHOT_TELEMETRY_TYPE_DEBUG1;
    }
    void run(int ms, std::vector<int> says = {}) {
        for (int i = 0; i < ms; i++, now += 1000) {
            for (unsigned m = 0; m < says.size(); m++) {
                if (says[m] >= 0 && i % 50 == 0) {
                    say(m, says[m]);
                }
            }
            escCheckUpdate(now);
        }
    }
    std::string warning() {
        char text[32] = "";
        return escCheckWarning(text) ? text : "";
    }
};

TEST_F(EscCheck, AsksListensAndStopsAsking)
{
    run(200);
    ASSERT_EQ(commands, std::vector<int>({ DSHOT_CMD_EXTENDED_TELEMETRY_ENABLE }));
    for (int i = 0; i < 4; i++) {
        EXPECT_TRUE(dshotTelemetryState.motorState[i].telemetryTypes & (1 << DSHOT_TELEMETRY_TYPE_STATE_EVENTS));
        EXPECT_EQ(escCheckResult(i), ESC_CHECK_SILENT);
    }
    run(10000, { 0x80, 0x80, 0xB2, 0 });
    EXPECT_EQ(commands.size(), 1u);
    EXPECT_EQ(escCheckResult(0), ESC_CHECK_GOOD);
    EXPECT_EQ(escCheckResult(2), 0xB2);
    EXPECT_EQ(escCheckResult(3), ESC_CHECK_UNABLE);
    EXPECT_EQ(escCheckResult(4), ESC_CHECK_SILENT);
    EXPECT_EQ(escCheckResult(200), ESC_CHECK_SILENT);
}

TEST_F(EscCheck, OtherFirmwareIsAskedLessAndLess)
{
    run(60000);
    EXPECT_LE(commands.size(), 7u);
    EXPECT_GE(commands.size(), 5u);
    run(200, { 0xff, 0x72, 0xff, 0x01 }); // what another firmware may send there
    for (int i = 0; i < 4; i++) {
        EXPECT_EQ(escCheckResult(i), ESC_CHECK_SILENT);
    }
    EXPECT_EQ(warning(), "");
}

TEST_F(EscCheck, AReasonIsHandedOnAndIsNoFault)
{
    run(200, { 0x40, 0x53, 0x6f, 0x80 });
    EXPECT_EQ(escCheckResult(0), 0x40);
    EXPECT_EQ(escCheckResult(1), 0x53);
    EXPECT_EQ(escCheckResult(2), 0x6f);
    EXPECT_EQ(warning(), "");
}

TEST_F(EscCheck, ABatteryThatComesLaterIsNoticed)
{
    run(60000);
    commands.clear();
    battery = BATTERY_OK;
    run(4000);
    EXPECT_GE(commands.size(), 1u);
    EXPECT_LE(commands.size(), 2u);
    run(60000);
    EXPECT_LE(commands.size(), 8u);
}

TEST_F(EscCheck, AnEscThatRestartedIsAskedAgain)
{
    run(1000, { 0x80, 0x80, 0x80, 0x80 });
    run(2500);
    EXPECT_EQ(escCheckResult(1), ESC_CHECK_GOOD);
    EXPECT_TRUE(commands.empty());
    run(1500, { 0x80, -1, 0x80, 0x80 });
    EXPECT_EQ(escCheckResult(1), ESC_CHECK_SILENT);
    EXPECT_EQ(commands.size(), 1u);
}

TEST_F(EscCheck, NeverWhileAMotorTurnsOrArmed)
{
    turning = true;
    run(5000);
    turning = false;
    ENABLE_ARMING_FLAG(ARMED);
    run(5000);
    EXPECT_TRUE(commands.empty());
}

TEST_F(EscCheck, ArmingGoesBackToSpeedsOnlyAndStillTellsThemApart)
{
    run(1000, { 0x80, 0x80, 0x80, 0x80 });
    commands.clear();
    memset(&dshotTelemetryState, 0, sizeof(dshotTelemetryState)); // dshotCleanTelemetryData()
    escCheckArming();
    EXPECT_EQ(commands, std::vector<int>({ DSHOT_CMD_EXTENDED_TELEMETRY_DISABLE }));
    EXPECT_TRUE(dshotTelemetryState.motorState[3].telemetryTypes & (1 << DSHOT_TELEMETRY_TYPE_STATE_EVENTS));
    commands.clear();
    motorConfigMutable()->dev.useDshotEdt = 1;
    escCheckArming();
    EXPECT_TRUE(commands.empty());
}

TEST_F(EscCheck, TheWarningNamesMotorAndPhase)
{
    const int good = 0x80;
    run(300, { good, good, good, good });
    EXPECT_EQ(warning(), "");
    run(300, { good, 0x80 | ESC_FAULT_WIRE << 3 | 2, good, good });
    EXPECT_EQ(warning(), "M2 WIRE B");
    run(300, { 0x80 | ESC_FAULT_NO_MOTOR << 3 | 7, good, good, 0x80 | ESC_FAULT_HIGH_SIDE << 3 | 5 });
    EXPECT_EQ(warning(), "M4 PHASE AC");
    run(300, { 0x80 | ESC_FAULT_NO_MOTOR << 3 | 7, good, good, good });
    EXPECT_EQ(warning(), "NO MOTOR 1");
    run(300, { 0x80 | ESC_FAULT_FEEDBACK << 3 | 4, good, good, good });
    EXPECT_EQ(warning(), "M1 SENSE C");
    run(300, { 0, good, good, good });
    EXPECT_EQ(warning(), "");
}
