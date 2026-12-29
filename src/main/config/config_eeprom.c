/*
 * This file is part of Cleanflight and Betaflight.
 *
 * Cleanflight and Betaflight are free software. You can redistribute
 * this software and/or modify this software under the terms of the
 * GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option)
 * any later version.
 *
 * Cleanflight and Betaflight are distributed in the hope that they
 * will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this software.
 *
 * If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "platform.h"

#include "build/build_config.h"

#include "common/crc.h"
#include "common/utils.h"

#include "config/config_eeprom.h"
#include "config/config_eeprom_impl.h"
#include "config/config_streamer.h"
#include "config/config_streamer_impl.h"

#include "fc/board_setup.h"

#include "pg/pg.h"
#include "pg/pg_ids.h"
#include "config/config.h"

#ifdef CONFIG_IN_SDCARD
#include "io/asyncfatfs/asyncfatfs.h"
#endif

#include "drivers/flash/flash.h"
#include "drivers/system.h"

static uint16_t eepromConfigSize;

#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
#define CONFIG_SLOT_COUNT          2
#define CONFIG_SLOT_TRAILER_MAGIC  0x43464752U // "RGFC" little-endian
#define CONFIG_SLOT_TRAILER_VERSION 1

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    uint32_t sequence;
    uint32_t configSize;
    uint16_t crc;
    uint16_t reserved;
} PG_PACKED configSlotTrailer_t;

STATIC_ASSERT(sizeof(configSlotTrailer_t) <= CONFIG_STREAMER_BUFFER_SIZE, config_slot_trailer_too_large);

static const uint8_t *activeConfigStart = (const uint8_t *)&__config_start;
static const uint8_t *activeConfigEnd = (const uint8_t *)&__config_end;
static int activeConfigSlot = -1;
static uint32_t activeConfigSequence = 0;
static bool activeConfigIsRedundant = false;

static void selectEEPROMConfig(void);
static bool redundantConfigSlotIsValid(int slot, uint16_t *configSize, uint32_t *sequence);

static size_t configStorageSize(void)
{
    return (const uint8_t *)&__config_end - (const uint8_t *)&__config_start;
}

static bool redundantConfigStorageUsable(void)
{
    return configStorageSize() >= (FLASH_PAGE_SIZE * CONFIG_SLOT_COUNT);
}

static size_t redundantConfigSlotSize(void)
{
    return FLASH_PAGE_SIZE;
}

static uintptr_t redundantConfigSlotAddress(int slot)
{
    return (uintptr_t)&__config_start + ((uintptr_t)slot * redundantConfigSlotSize());
}

static uintptr_t redundantConfigTrailerAddress(int slot)
{
    return redundantConfigSlotAddress(slot) + redundantConfigSlotSize() - CONFIG_STREAMER_BUFFER_SIZE;
}

static const uint8_t *configReadStart(void)
{
    return activeConfigStart;
}

static const uint8_t *configReadEnd(void)
{
    return activeConfigEnd;
}

static uint16_t configSlotTrailerCrc(const configSlotTrailer_t *trailer)
{
    return crc16_ccitt_update(0xFFFF, trailer, offsetof(configSlotTrailer_t, crc));
}
#else
static const uint8_t *configReadStart(void)
{
    return (const uint8_t *)&__config_start;
}

static const uint8_t *configReadEnd(void)
{
    return (const uint8_t *)&__config_end;
}
#endif

typedef enum {
    CR_CLASSICATION_SYSTEM   = 0,
    CR_CLASSICATION_PROFILE_LAST = CR_CLASSICATION_SYSTEM,
} configRecordFlags_e;

#define CR_CLASSIFICATION_MASK  (0x3)
#define CRC_START_VALUE         0xFFFF
#define CRC_CHECK_VALUE         0x1D0F  // pre-calculated value of CRC that includes the CRC itself

// Header for the saved copy.
typedef struct {
    uint8_t eepromConfigVersion;
    uint8_t magic_be;           // magic number, should be 0xBE
} PG_PACKED configHeader_t;

// Header for each stored PG.
typedef struct {
    // split up.
    uint16_t size;
    pgn_t pgn;
    uint8_t version;

    // lower 2 bits used to indicate system or profile number, see CR_CLASSIFICATION_MASK
    uint8_t flags;

    uint8_t pg[];
} PG_PACKED configRecord_t;

// Footer for the saved copy.
typedef struct {
    uint16_t terminator;
} PG_PACKED configFooter_t;
// checksum is appended just after footer. It is not included in footer to make checksum calculation consistent

// Used to check the compiler packing at build time.
typedef struct {
    uint8_t byte;
    uint32_t word;
} PG_PACKED packingTest_t;

#if defined(CONFIG_IN_EXTERNAL_FLASH) || defined(CONFIG_IN_MEMORY_MAPPED_FLASH)
static MMFLASH_CODE bool loadEEPROMFromExternalFlash(void)
{
    const flashPartition_t *flashPartition = flashPartitionFindByType(FLASH_PARTITION_TYPE_CONFIG);
    const flashGeometry_t *flashGeometry = flashGetGeometry();

    uint32_t flashStartAddress = flashPartition->startSector * flashGeometry->sectorSize;

    uint32_t totalBytesRead = 0;
    int bytesRead = 0;

    bool success = false;
#ifdef CONFIG_IN_MEMORY_MAPPED_FLASH
    flashMemoryMappedModeDisable();
#endif
    do {
        bytesRead = flashReadBytes(flashStartAddress + totalBytesRead, &eepromData[totalBytesRead], EEPROM_SIZE - totalBytesRead);
        if (bytesRead > 0) {
            totalBytesRead += bytesRead;
            success = (totalBytesRead == EEPROM_SIZE);
        }
    } while (!success && bytesRead > 0);
#ifdef CONFIG_IN_MEMORY_MAPPED_FLASH
    flashMemoryMappedModeEnable();
#endif

    return success;
}

#ifdef CONFIG_IN_MEMORY_MAPPED_FLASH
MMFLASH_CODE_NOINLINE void saveEEPROMToMemoryMappedFlash(void)
{
    const flashPartition_t *flashPartition = flashPartitionFindByType(FLASH_PARTITION_TYPE_CONFIG);
    const flashGeometry_t *flashGeometry = flashGetGeometry();

    uint32_t flashSectorSize = flashGeometry->sectorSize;
    uint32_t flashPageSize = flashGeometry->pageSize;

    uint32_t flashStartAddress = flashPartition->startSector * flashGeometry->sectorSize;

    uint32_t bytesRemaining = EEPROM_SIZE;
    uint32_t offset = 0;

    flashMemoryMappedModeDisable();

    do {
        uint32_t flashAddress = flashStartAddress + offset;

        uint32_t bytesToWrite = bytesRemaining;
        if (bytesToWrite > flashPageSize) {
            bytesToWrite = flashPageSize;
        }

        bool onSectorBoundary = flashAddress % flashSectorSize == 0;
        if (onSectorBoundary) {
            flashEraseSector(flashAddress);
        }

        flashPageProgram(flashAddress, (uint8_t *)&eepromData[offset], bytesToWrite, NULL);

        bytesRemaining -= bytesToWrite;
        offset += bytesToWrite;
    } while (bytesRemaining > 0);

    flashWaitForReady();

    flashMemoryMappedModeEnable();
}
#endif

#elif defined(CONFIG_IN_SDCARD)

enum {
    FILE_STATE_NONE = 0,
    FILE_STATE_BUSY = 1,
    FILE_STATE_FAILED,
    FILE_STATE_COMPLETE,
};

uint8_t fileState = FILE_STATE_NONE;

const char *defaultSDCardConfigFilename = "CONFIG.BIN";

void saveEEPROMToSDCardCloseContinue(void)
{
    if (fileState != FILE_STATE_FAILED) {
        fileState = FILE_STATE_COMPLETE;
    }
}

void saveEEPROMToSDCardWriteContinue(afatfsFilePtr_t file)
{
    if (!file) {
        fileState = FILE_STATE_FAILED;
        return;
    }

    uint32_t totalBytesWritten = 0;
    uint32_t bytesWritten = 0;
    bool success;

    do {
        bytesWritten = afatfs_fwrite(file, &eepromData[totalBytesWritten], EEPROM_SIZE - totalBytesWritten);
        totalBytesWritten += bytesWritten;
        success = (totalBytesWritten == EEPROM_SIZE);

        afatfs_poll();
    } while (!success && afatfs_getLastError() == AFATFS_ERROR_NONE);

    if (!success) {
        fileState = FILE_STATE_FAILED;
    }

    while (!afatfs_fclose(file, saveEEPROMToSDCardCloseContinue)) {
        afatfs_poll();
    }
}

bool saveEEPROMToSDCard(void)
{
    fileState = FILE_STATE_BUSY;
    bool result = afatfs_fopen(defaultSDCardConfigFilename, "w+", saveEEPROMToSDCardWriteContinue);
    if (!result) {
        return false;
    }

    while (fileState == FILE_STATE_BUSY) {
        afatfs_poll();
    }

    while (!afatfs_flush()) {
        afatfs_poll();
    };

    return (fileState == FILE_STATE_COMPLETE);
}

void loadEEPROMFromSDCardCloseContinue(void)
{
    if (fileState != FILE_STATE_FAILED) {
        fileState = FILE_STATE_COMPLETE;
    }
}

void loadEEPROMFromSDCardReadContinue(afatfsFilePtr_t file)
{
    if (!file) {
        fileState = FILE_STATE_FAILED;
        return;
    }

    fileState = FILE_STATE_BUSY;

    uint32_t totalBytesRead = 0;
    uint32_t bytesRead = 0;
    bool success;

    if (afatfs_feof(file)) {
        // empty file, nothing to load.
        memset(eepromData, 0x00, EEPROM_SIZE);
        success = true;
    } else {

        do {
            bytesRead = afatfs_fread(file, &eepromData[totalBytesRead], EEPROM_SIZE - totalBytesRead);
            totalBytesRead += bytesRead;
            success = (totalBytesRead == EEPROM_SIZE);

            afatfs_poll();
        } while (!success && afatfs_getLastError() == AFATFS_ERROR_NONE);
    }

    if (!success) {
        fileState = FILE_STATE_FAILED;
    }

    while (!afatfs_fclose(file, loadEEPROMFromSDCardCloseContinue)) {
        afatfs_poll();
    }

    return;
}

bool loadEEPROMFromSDCard(void)
{
    fileState = FILE_STATE_BUSY;
    // use "w+" mode here to ensure the file is created now - in w+ mode we can read and write and the seek position is 0 on existing files, ready for reading.
    bool result = afatfs_fopen(defaultSDCardConfigFilename, "w+", loadEEPROMFromSDCardReadContinue);
    if (!result) {
        return false;
    }

    while (fileState == FILE_STATE_BUSY) {
        afatfs_poll();
    }

    return (fileState == FILE_STATE_COMPLETE);
}
#endif

void initEEPROM(void)
{
    // Verify that this architecture packs as expected.
    STATIC_ASSERT(offsetof(packingTest_t, byte) == 0, byte_packing_test_failed);
    STATIC_ASSERT(offsetof(packingTest_t, word) == 1, word_packing_test_failed);
    STATIC_ASSERT(sizeof(packingTest_t) == 5, overall_packing_test_failed);

    STATIC_ASSERT(sizeof(configFooter_t) == 2, footer_size_failed);
    STATIC_ASSERT(sizeof(configRecord_t) == 6, record_size_failed);

#if defined(ENABLE_CONFIG_FLASH_INIT)
    // Map the flash-resident config into the readable memory window before the
    // memory-mapped reads below (ensureEEPROMStructureIsValid / readEEPROM).
    configFlashInit();
#endif

#if defined(CONFIG_IN_FILE)
    bool eepromLoaded = loadEEPROMFromFile();
    if (!eepromLoaded) {
        // File read failed - just die now
        failureMode(FAILURE_FILE_READ_FAILED);
    }
#elif defined(CONFIG_IN_EXTERNAL_FLASH) || defined(CONFIG_IN_MEMORY_MAPPED_FLASH)
    bool eepromLoaded = loadEEPROMFromExternalFlash();
    if (!eepromLoaded) {
        // Flash read failed - just die now
        failureMode(FAILURE_FLASH_READ_FAILED);
    }
#elif defined(CONFIG_IN_SDCARD)
    bool eepromLoaded = loadEEPROMFromSDCard();
    if (!eepromLoaded) {
        // SDCard read failed - just die now
        failureMode(FAILURE_SDCARD_READ_FAILED);
    }
#endif

#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
    selectEEPROMConfig();
#endif
}

static bool isEEPROMVersionValidAt(const uint8_t *start)
{
    const configHeader_t *header = (const configHeader_t *)start;

    if (header->eepromConfigVersion != EEPROM_CONF_VERSION) {
        return false;
    }

    return true;
}

bool isEEPROMVersionValid(void)
{
    return isEEPROMVersionValidAt(configReadStart());
}

// Scan the EEPROM config. Returns true if the config is valid.
static bool isEEPROMStructureValidAt(const uint8_t *start, const uint8_t *end, uint16_t *configSize)
{
    const uint8_t *p = start;
    const configHeader_t *header = (const configHeader_t *)p;

    if (header->magic_be != 0xBE) {
        return false;
    }

    uint16_t crc = CRC_START_VALUE;
    crc = crc16_ccitt_update(crc, header, sizeof(*header));
    p += sizeof(*header);

    for (;;) {
        const configRecord_t *record = (const configRecord_t *)p;

        if (record->size == 0) {
            // Found the end.  Stop scanning.
            break;
        }
        if (p + record->size >= end
            || record->size < sizeof(*record)) {
            // Too big or too small.
            return false;
        }

        crc = crc16_ccitt_update(crc, p, record->size);

        p += record->size;
    }

    const configFooter_t *footer = (const configFooter_t *)p;
    crc = crc16_ccitt_update(crc, footer, sizeof(*footer));
    p += sizeof(*footer);

    // include stored CRC in the CRC calculation
    const uint16_t *storedCrc = (const uint16_t *)p;
    crc = crc16_ccitt_update(crc, storedCrc, sizeof(*storedCrc));
    p += sizeof(*storedCrc);

    if (configSize) {
        *configSize = p - start;
    }

    // CRC has the property that if the CRC itself is included in the calculation the resulting CRC will have constant value
    return crc == CRC_CHECK_VALUE;
}

bool isEEPROMStructureValid(void)
{
    return isEEPROMStructureValidAt(configReadStart(), configReadEnd(), &eepromConfigSize);
}

bool isEEPROMUsingRedundantConfig(void)
{
#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
    return activeConfigIsRedundant || !redundantConfigStorageUsable();
#else
    return true;
#endif
}

bool isEEPROMRedundancyHealthy(void)
{
#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
    if (!redundantConfigStorageUsable()) {
        return true;
    }

    for (int slot = 0; slot < CONFIG_SLOT_COUNT; slot++) {
        uint32_t sequence = 0;
        if (!redundantConfigSlotIsValid(slot, NULL, &sequence) || sequence != activeConfigSequence) {
            return false;
        }
    }
#endif

    return true;
}

#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
static bool isSequenceNewer(uint32_t candidate, uint32_t current)
{
    return (int32_t)(candidate - current) > 0;
}

static bool redundantConfigSlotIsValid(int slot, uint16_t *configSize, uint32_t *sequence)
{
    const configSlotTrailer_t *trailer = (const configSlotTrailer_t *)redundantConfigTrailerAddress(slot);
    if (trailer->magic != CONFIG_SLOT_TRAILER_MAGIC
        || trailer->version != CONFIG_SLOT_TRAILER_VERSION
        || trailer->size != sizeof(*trailer)
        || trailer->sequence == 0
        || trailer->crc != configSlotTrailerCrc(trailer)) {
        return false;
    }

    uint16_t slotConfigSize = 0;
    const uint8_t *slotStart = (const uint8_t *)redundantConfigSlotAddress(slot);
    const uint8_t *slotEnd = (const uint8_t *)redundantConfigTrailerAddress(slot);
    if (!isEEPROMStructureValidAt(slotStart, slotEnd, &slotConfigSize)) {
        return false;
    }

    if (trailer->configSize != slotConfigSize) {
        return false;
    }

    if (configSize) {
        *configSize = slotConfigSize;
    }
    if (sequence) {
        *sequence = trailer->sequence;
    }

    return true;
}

static void activateRedundantConfigSlot(int slot, uint16_t configSize, uint32_t sequence)
{
    activeConfigStart = (const uint8_t *)redundantConfigSlotAddress(slot);
    activeConfigEnd = (const uint8_t *)redundantConfigTrailerAddress(slot);
    activeConfigSlot = slot;
    activeConfigSequence = sequence;
    activeConfigIsRedundant = true;
    eepromConfigSize = configSize;
}

static void activateLegacyConfig(uint16_t configSize)
{
    activeConfigStart = (const uint8_t *)&__config_start;
    activeConfigEnd = (const uint8_t *)redundantConfigSlotAddress(1);
    activeConfigSlot = -1;
    activeConfigSequence = 0;
    activeConfigIsRedundant = false;
    eepromConfigSize = configSize;
}

static void selectEEPROMConfig(void)
{
    activeConfigStart = (const uint8_t *)&__config_start;
    activeConfigEnd = (const uint8_t *)&__config_end;
    activeConfigSlot = -1;
    activeConfigSequence = 0;
    activeConfigIsRedundant = false;

    if (!redundantConfigStorageUsable()) {
        return;
    }

    int bestSlot = -1;
    uint16_t bestConfigSize = 0;
    uint32_t bestSequence = 0;

    for (int slot = 0; slot < CONFIG_SLOT_COUNT; slot++) {
        uint16_t slotConfigSize = 0;
        uint32_t slotSequence = 0;
        if (!redundantConfigSlotIsValid(slot, &slotConfigSize, &slotSequence)) {
            continue;
        }

        if (bestSlot < 0 || isSequenceNewer(slotSequence, bestSequence)) {
            bestSlot = slot;
            bestConfigSize = slotConfigSize;
            bestSequence = slotSequence;
        }
    }

    if (bestSlot >= 0) {
        activateRedundantConfigSlot(bestSlot, bestConfigSize, bestSequence);
        return;
    }

    uint16_t legacyConfigSize = 0;
    const uint8_t *legacyStart = (const uint8_t *)&__config_start;
    const uint8_t *legacyEnd = (const uint8_t *)redundantConfigSlotAddress(1);
    if (isEEPROMStructureValidAt(legacyStart, legacyEnd, &legacyConfigSize)) {
        activateLegacyConfig(legacyConfigSize);
    }
}
#endif

uint16_t getEEPROMConfigSize(void)
{
    return eepromConfigSize;
}

size_t getEEPROMStorageSize(void)
{
#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
    if (redundantConfigStorageUsable()) {
        return redundantConfigSlotSize() - CONFIG_STREAMER_BUFFER_SIZE;
    }
#endif
#if defined(CONFIG_IN_EXTERNAL_FLASH) || defined(CONFIG_IN_MEMORY_MAPPED_FLASH)

    const flashPartition_t *flashPartition = flashPartitionFindByType(FLASH_PARTITION_TYPE_CONFIG);
    return FLASH_PARTITION_SECTOR_COUNT(flashPartition) * flashGetGeometry()->sectorSize;
#endif
#ifdef CONFIG_IN_RAM
    return EEPROM_SIZE;
#else
    return (const uint8_t*)&__config_end - (const uint8_t*)&__config_start;
#endif
}

// find config record for reg + classification (profile info) in EEPROM
// return NULL when record is not found
// this function assumes that EEPROM content is valid
static const configRecord_t *findEEPROM(const pgRegistry_t *reg, configRecordFlags_e classification)
{
    const uint8_t *p = configReadStart();
    p += sizeof(configHeader_t);             // skip header
    while (true) {
        const configRecord_t *record = (const configRecord_t *)p;
        if (record->size == 0
            || p + record->size >= configReadEnd()
            || record->size < sizeof(*record))
            break;
        if (pgN(reg) == record->pgn
            && (record->flags & CR_CLASSIFICATION_MASK) == classification)
            return record;
        p += record->size;
    }
    // record not found
    return NULL;
}

// Initialize all PG records from EEPROM.
// This functions processes all PGs sequentially, scanning EEPROM for each one. This is suboptimal,
//   but each PG is loaded/initialized exactly once and in defined order.
bool loadEEPROM(void)
{
    bool success = true;
#ifdef USE_GIGFLIGHT_SETUP
    const pgRegistry_t *newSetup = NULL;
#endif

    PG_FOREACH(reg) {
        const configRecord_t *rec = findEEPROM(reg, CR_CLASSICATION_SYSTEM);
        if (rec) {
            // config from EEPROM is available, use it to initialize PG. pgLoad will handle version mismatch
            if (!pgLoad(reg, rec->pg, rec->size - offsetof(configRecord_t, pg), rec->version)) {
                success = false;
            }
        } else {
            pgReset(reg);
            // Older AIO builds have no lane record. Its reset value exactly
            // reproduces their shared output. Nor do they have a setup record,
            // which follows from the other settings once those are loaded.
            // Keep all other PG checks strict.
#ifdef USE_GIGFLIGHT_SETUP
            if (pgN(reg) == PG_GIGFLIGHT_SETUP) {
                newSetup = reg;
            } else
#endif
            if (pgN(reg) != PG_GIGFLIGHT_LED_LANES) {
                success = false;
            }
        }
        *reg->fnv_hash = fnv_update(FNV_OFFSET_BASIS, reg->address, pgSize(reg));
    }

#ifdef USE_GIGFLIGHT_SETUP
    if (newSetup && success) {
        // Not hashed again: it differs from what is stored, so the next save writes it.
        boardSetupMigrate();
    }
#endif

    return success;
}

static size_t calculateEEPROMPayloadSize(void)
{
    size_t payloadSize = sizeof(configHeader_t);

    PG_FOREACH(reg) {
        payloadSize += sizeof(configRecord_t) + pgSize(reg);
    }

    payloadSize += sizeof(configFooter_t) + sizeof(uint16_t);

    return payloadSize;
}

#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
static int redundantConfigWriteSlot(void)
{
    if (activeConfigSlot < 0) {
        return 1;
    }

    if (activeConfigSlot == 0) {
        return 1;
    }

    return 0;
}

static uint32_t redundantConfigNextSequence(void)
{
    uint32_t sequence = activeConfigSequence + 1;
    if (sequence == 0) {
        sequence = 1;
    }

    return sequence;
}

static bool writeRedundantConfigTrailer(int slot, uint32_t payloadSize, uint32_t sequence)
{
    configSlotTrailer_t trailer = {
        .magic = CONFIG_SLOT_TRAILER_MAGIC,
        .version = CONFIG_SLOT_TRAILER_VERSION,
        .size = sizeof(configSlotTrailer_t),
        .sequence = sequence,
        .configSize = payloadSize,
        .crc = 0,
        .reserved = 0,
    };
    trailer.crc = configSlotTrailerCrc(&trailer);

    config_streamer_t streamer;
    config_streamer_init(&streamer);
    config_streamer_start(&streamer, redundantConfigTrailerAddress(slot), CONFIG_STREAMER_BUFFER_SIZE);
    config_streamer_write(&streamer, (uint8_t *)&trailer, sizeof(trailer));
    config_streamer_flush(&streamer);

    return config_streamer_finish(&streamer) == CONFIG_RESULT_SUCCESS;
}

static bool activateWrittenRedundantConfigSlot(int slot)
{
    uint16_t configSize = 0;
    uint32_t sequence = 0;
    if (!redundantConfigSlotIsValid(slot, &configSize, &sequence)) {
        return false;
    }

    activateRedundantConfigSlot(slot, configSize, sequence);

    return true;
}
#endif

static bool writeSettingsToEEPROM(void)
{
    bool configChanged = !isEEPROMVersionValid() || !isEEPROMStructureValid();
    bool dirtyConfig = configChanged;

#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
    bool mirrorConfig = false;
    if (!activeConfigIsRedundant) {
        configChanged = true;
        dirtyConfig = true;
    } else if (!isEEPROMRedundancyHealthy()) {
        mirrorConfig = true;
        dirtyConfig = true;
    }
#endif

    configHeader_t header = {
        .eepromConfigVersion =  EEPROM_CONF_VERSION,
        .magic_be =             0xBE,
    };

    PG_FOREACH(reg) {
        if (*reg->fnv_hash != fnv_update(FNV_OFFSET_BASIS, reg->address, pgSize(reg))) {
            configChanged = true;
            dirtyConfig = true;
        }
    }

    // Only write the config if it has changed
    if (dirtyConfig) {
        const size_t payloadSize = calculateEEPROMPayloadSize();
        uintptr_t writeAddress = (uintptr_t)&__config_start;
        size_t writeCapacity = (const uint8_t *)&__config_end - (const uint8_t *)&__config_start;

#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
        int writeSlot = -1;
        uint32_t writeSequence = 0;
        if (redundantConfigStorageUsable()) {
            writeSlot = redundantConfigWriteSlot();
            writeSequence = mirrorConfig && !configChanged ? activeConfigSequence : redundantConfigNextSequence();
            writeAddress = redundantConfigSlotAddress(writeSlot);
            writeCapacity = redundantConfigSlotSize() - CONFIG_STREAMER_BUFFER_SIZE;
        }
#endif

        if (payloadSize > writeCapacity || payloadSize > UINT16_MAX) {
            return false;
        }

        config_streamer_t streamer;
        config_streamer_init(&streamer);

        config_streamer_start(&streamer, writeAddress, writeCapacity);

        config_streamer_write(&streamer, (uint8_t *)&header, sizeof(header));
        uint16_t crc = CRC_START_VALUE;
        crc = crc16_ccitt_update(crc, (uint8_t *)&header, sizeof(header));
        PG_FOREACH(reg) {
            const uint16_t regSize = pgSize(reg);
            configRecord_t record = {
                .size = sizeof(configRecord_t) + regSize,
                .pgn = pgN(reg),
                .version = pgVersion(reg),
                .flags = 0,
            };

            record.flags |= CR_CLASSICATION_SYSTEM;
            config_streamer_write(&streamer, (uint8_t *)&record, sizeof(record));
            crc = crc16_ccitt_update(crc, (uint8_t *)&record, sizeof(record));
            config_streamer_write(&streamer, reg->address, regSize);
            crc = crc16_ccitt_update(crc, reg->address, regSize);
        }

        configFooter_t footer = {
            .terminator = 0,
        };

        config_streamer_write(&streamer, (uint8_t *)&footer, sizeof(footer));
        crc = crc16_ccitt_update(crc, (uint8_t *)&footer, sizeof(footer));

        // include inverted CRC in big endian format in the CRC
        const uint16_t invertedBigEndianCrc = ~(((crc & 0xFF) << 8) | (crc >> 8));
        config_streamer_write(&streamer, (uint8_t *)&invertedBigEndianCrc, sizeof(crc));

        config_streamer_flush(&streamer);

        if (config_streamer_finish(&streamer) != CONFIG_RESULT_SUCCESS) {
            return false;
        }

#if defined(USE_REDUNDANT_CONFIG) && defined(CONFIG_IN_FLASH)
        if (writeSlot >= 0) {
            if (!writeRedundantConfigTrailer(writeSlot, payloadSize, writeSequence)) {
                return false;
            }

            return activateWrittenRedundantConfigSlot(writeSlot);
        }
#endif

        return true;
    } else {
        return true;
    }
}

void writeConfigToEEPROM(void)
{
    bool success = false;
    // write it
    for (int attempt = 0; attempt < 3 && !success; attempt++) {
        if (writeSettingsToEEPROM() && isEEPROMVersionValid() && isEEPROMStructureValid()) {
            success = true;

#if defined(CONFIG_IN_EXTERNAL_FLASH) || defined(CONFIG_IN_MEMORY_MAPPED_FLASH)
            // copy it back from flash to the in-memory buffer.
            success = loadEEPROMFromExternalFlash();
#endif
#ifdef CONFIG_IN_SDCARD
            // copy it back from flash to the in-memory buffer.
            success = loadEEPROMFromSDCard();
#endif
        }
    }

    if (success) {
        return;
    }

    // Flash write failed - just die now
    failureMode(FAILURE_CONFIG_STORE_FAILURE);
}
