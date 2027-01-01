/*
 * This file is part of Cleanflight, Betaflight and INAV.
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
 *
 * If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

// GIGFLIGHT's own MSP v2 messages. 0x47xx ("G") is outside the ranges that Betaflight (0x3000),
// INAV (0x2000) and the common set (0x1000) use, so merging upstream cannot collide with it.

// Sent by the GIGFLIGHT Configurator while it connects. Reply: U16 GIGFLIGHT_COMPAT_LEVEL.
#define MSP2_GIGFLIGHT_COMPAT               0x4749
#define MSP2_GIGFLIGHT_LED_LANES            0x474A // active mask, pixels, then four lane records
#define MSP2_GIGFLIGHT_SET_LED_LANES        0x474B // four lane records, persist via EEPROM_WRITE
#define MSP2_GIGFLIGHT_SETUP                0x474C // U8 what is missing before the first flight, U8 what the user checked (boardSetupStep_e), U8 the built-in receiver is in bind mode, then expressLrsBindHeard_t: U16 U16 S8 U8
#define MSP2_GIGFLIGHT_SET_SETUP            0x474D // U8 what the user checked, persist via EEPROM_WRITE
#define MSP2_GIGFLIGHT_GYRO_STREAM          0x474E // raw gyro for the bench, see sensors/gyro_stream.h. When the questions stop, so do the motors
#define MSP2_GIGFLIGHT_ESC_CHECK            0x474F // U8 motors, then for each what its ESC found, see fc/esc_check.h

// Raise this when a change makes an older GIGFLIGHT Configurator read or write settings wrongly
// (a changed MSP payload, a renumbered enum, a setting with a new meaning). The configurator holds
// the range of levels it supports and refuses to connect outside it. Additions that an older
// configurator can ignore do not need a new level.
#define GIGFLIGHT_COMPAT_LEVEL              1
