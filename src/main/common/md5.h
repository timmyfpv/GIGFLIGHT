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

#pragma once

#include <stddef.h>
#include <stdint.h>

#define MD5_DIGEST_LENGTH 16

typedef struct md5Context_s {
    uint32_t state[4];
    uint64_t length;    // bytes processed
    uint8_t buffer[64];
} md5Context_t;

void md5Init(md5Context_t *ctx);
void md5Update(md5Context_t *ctx, const void *data, size_t len);
void md5Final(md5Context_t *ctx, uint8_t digest[MD5_DIGEST_LENGTH]);
