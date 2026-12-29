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

#include "pg/pg.h"

// What a new board needs before its first flight. A board whose arm switch was set up before this check
// existed counts as checked, see loadEEPROM().
typedef enum {
    SETUP_ORIENTATION = (1 << 0),   // how the board sits in the frame was looked at
    SETUP_PROPS       = (1 << 1),   // which way the props turn was looked at
    SETUP_ARM_SWITCH  = (1 << 2),   // there is a way to arm
    SETUP_BINDING     = (1 << 3),   // the built-in receiver is bound
} boardSetupStep_e;

// The two that only the user can tell. The others follow from the settings.
#define SETUP_CHECKS (SETUP_ORIENTATION | SETUP_PROPS)

typedef struct boardSetup_s {
    uint8_t checked;
} boardSetup_t;

PG_DECLARE(boardSetup_t, boardSetup);

uint8_t boardSetupMissing(void);
void boardSetupMigrate(void);
