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

#include "platform.h"

#ifdef USE_GIGFLIGHT_SETUP

#include "config/feature.h"

#include "fc/rc_controls.h"
#include "fc/rc_modes.h"

#include "pg/pg_ids.h"
#include "pg/rx_spi.h"
#include "pg/rx_spi_expresslrs.h"

#include "rx/rx_spi.h"

#include "board_setup.h"

PG_REGISTER(boardSetup_t, boardSetup, PG_GIGFLIGHT_SETUP, 0);

static bool hasArmSwitch(void)
{
    for (int i = 0; i < MAX_MODE_ACTIVATION_CONDITION_COUNT; i++) {
        const modeActivationCondition_t *mac = modeActivationConditions(i);
        if (mac->modeId == BOXARM && (IS_RANGE_USABLE(&mac->range) || mac->linkedTo)) {
            return true;
        }
    }
    return false;
}

static bool needsBinding(void)
{
#ifdef USE_RX_EXPRESSLRS
    if (featureIsEnabled(FEATURE_RX_SPI) && rxSpiConfig()->rx_spi_protocol == RX_SPI_EXPRESSLRS) {
        for (unsigned i = 0; i < sizeof(rxExpressLrsSpiConfig()->UID); i++) {
            if (rxExpressLrsSpiConfig()->UID[i]) {
                return false;
            }
        }
        return true;
    }
#endif
    return false;
}

uint8_t boardSetupMissing(void)
{
    uint8_t missing = SETUP_CHECKS & ~boardSetup()->checked;
    if (!hasArmSwitch() && !isUsingSticksForArming()) {
        missing |= SETUP_ARM_SWITCH;
    }
    if (needsBinding()) {
        missing |= SETUP_BINDING;
    }
    return missing;
}

// The settings were stored by a version without this check. With an arm switch they belong to an aircraft
// that flies, and an update must not ground it.
void boardSetupMigrate(void)
{
    if (hasArmSwitch()) {
        boardSetupMutable()->checked = SETUP_CHECKS;
    }
}
#endif // USE_GIGFLIGHT_SETUP
