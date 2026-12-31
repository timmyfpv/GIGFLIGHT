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

/*
 * Based on https://github.com/ExpressLRS/ExpressLRS
 * Thanks to AlessandroAU, original creator of the ExpressLRS project.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "drivers/timer.h"
#include "rx/expresslrs_common.h"

bool expressLrsSpiInit(const struct rxSpiConfig_s *rxConfig, struct rxRuntimeState_s *rxRuntimeState, rxSpiExtiConfig_t *extiConfig);
void expressLrsSetRcDataFromPayload(uint16_t *rcData, const uint8_t *payload);
rx_spi_received_e expressLrsDataReceived(uint8_t *payload);
rx_spi_received_e processRFPacket(volatile uint8_t *payload, uint32_t timeStampUs);
bool expressLrsIsFhssReq(void);
void expressLrsDoTelem(void);
bool expressLrsTelemRespReq(void);
void expressLrsSetRfPacketStatus(rx_spi_received_e status);
uint32_t expressLrsGetCurrentFreq(void);
volatile uint8_t *expressLrsGetRxBuffer(void);
volatile uint8_t *expressLrsGetTelemetryBuffer(void);
volatile uint8_t *expressLrsGetPayloadBuffer(void);
void expressLrsHandleTelemetryUpdate(void);
void expressLrsStop(void);
#ifdef USE_RX_SX1280
struct sx1280SelfTest_s;
// On the core that runs the receiver. The link is lost and comes back by itself
void expressLrsRadioTest(struct sx1280SelfTest_s *result);
#endif
bool expressLrsIsBinding(void);

// What the receiver hears in bind mode, to find out why a radio does not bind
typedef struct expressLrsBindHeard_s {
    uint16_t packets;   // anything that looked like a packet, noise too. Counts on and wraps
    uint16_t valid;     // from an ExpressLRS 4 transmitter in bind mode
    int8_t rssi;        // dBm, the strongest one lately, 0 for none
    bool v3;            // an ExpressLRS 3 transmitter called lately
} expressLrsBindHeard_t;
expressLrsBindHeard_t expressLrsBindHeard(void);
#ifdef USE_RX_SPI_MULTICORE
// Called on core 0 for the work the receiver (on core 1) must not do itself
void expressLrsProcessDeferred(void);
#endif
void expressLrsISR(bool runAlways);
