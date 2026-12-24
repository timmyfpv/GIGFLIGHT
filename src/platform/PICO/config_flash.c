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

#include <string.h>

#include "platform.h"
#include "drivers/system.h"
#include "config/config_streamer.h"

#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/structs/qmi.h"

#ifdef USE_MULTICORE
#include "pico/multicore.h"
#endif

void picoProgramFlashWait(void)
{
    while (qmi_hw->direct_csr & QMI_DIRECT_CSR_EN_BITS) {
        tight_loop_contents();
    }
}

#if defined(CONFIG_IN_FLASH)

void configUnlock(void)
{
    // NOOP
}

void configLock(void)
{
    // NOOP
}

void configClearFlags(void)
{
    // NOOP
}

configStreamerResult_e configWriteWord(uintptr_t address, config_streamer_buffer_type_t *buffer)
{
    // pico-sdk flash_range functions use the offset from start of FLASH
    uint32_t flash_offs = address - XIP_BASE;

    // Erasing and programming use the same bus as the blackbox flash
    picoProgramFlashWait();

#ifdef USE_MULTICORE
    // XIP is unavailable while erasing/programming, so park core 1 (in RAM) meanwhile
    multicore_lockout_start_blocking();
#endif

    uint32_t interrupts = save_and_disable_interrupts();

    if ((flash_offs % FLASH_SECTOR_SIZE) == 0) {
        // Erase the flash sector before writing
        flash_range_erase(flash_offs, FLASH_SECTOR_SIZE);
    }

    STATIC_ASSERT(CONFIG_STREAMER_BUFFER_SIZE == sizeof(config_streamer_buffer_type_t) * CONFIG_STREAMER_BUFFER_SIZE,  "CONFIG_STREAMER_BUFFER_SIZE does not match written size");

    // Write data to flash
    flash_range_program(flash_offs, buffer, CONFIG_STREAMER_BUFFER_SIZE);

    restore_interrupts(interrupts);

#ifdef USE_MULTICORE
    multicore_lockout_end_blocking();
#endif

    return CONFIG_RESULT_SUCCESS;
}

#endif // CONFIG_IN_FLASH
