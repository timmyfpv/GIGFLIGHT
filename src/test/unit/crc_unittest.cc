/*
 * This file is part of GIGFLIGHT.
 *
 * GIGFLIGHT is free software. You can redistribute this software
 * and/or modify this software under the terms of the GNU General
 * Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later
 * version.
 *
 * It is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE.
 *
 * See the GNU General Public License for more details.
 */

#include <stdint.h>

extern "C" {
    #include "platform.h"
    #include "common/crc.h"
}

#include "unittest_macros.h"
#include "gtest/gtest.h"

// The definitions, a bit at a time
static uint16_t slow16(uint16_t crc, uint8_t a)
{
    crc ^= (uint16_t)a << 8;
    for (int i = 0; i < 8; i++) {
        crc = crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1;
    }
    return crc;
}

static uint8_t slow8(uint8_t crc, uint8_t a, uint8_t poly)
{
    crc ^= a;
    for (int i = 0; i < 8; i++) {
        crc = crc & 0x80 ? (crc << 1) ^ poly : crc << 1;
    }
    return crc;
}

TEST(CrcTest, Crc16EveryValueOfCrcAndByte)
{
    for (unsigned crc = 0; crc < 0x10000; crc++) {
        for (unsigned a = 0; a < 0x100; a++) {
            ASSERT_EQ(slow16(crc, a), crc16_ccitt(crc, a)) << crc << " " << a;
        }
    }
}

TEST(CrcTest, Crc8EveryValueOfCrcAndByte)
{
    for (unsigned crc = 0; crc < 0x100; crc++) {
        for (unsigned a = 0; a < 0x100; a++) {
            ASSERT_EQ(slow8(crc, a, 0xD5), crc8_dvb_s2(crc, a));
            ASSERT_EQ(slow8(crc, a, 0xBA), crc8_poly_0xba(crc, a));
        }
    }
}

TEST(CrcTest, KnownAnswers)
{
    EXPECT_EQ(0x31C3, crc16_ccitt_update(0, "123456789", 9));
    EXPECT_EQ(0xBC, crc8_dvb_s2_update(0, "123456789", 9));
}
