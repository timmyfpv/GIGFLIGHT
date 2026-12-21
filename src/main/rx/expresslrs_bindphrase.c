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

#ifdef USE_RX_EXPRESSLRS_BIND_PHRASE

#include "common/md5.h"

#include "expresslrs_bindphrase.h"

void expressLrsUidFromBindPhrase(const char *phrase, uint8_t uid[ELRS_UID_LENGTH])
{
    static const char prefix[] = "-DMY_BINDING_PHRASE=\"";
    static const char suffix[] = "\"";

    md5Context_t ctx;
    uint8_t digest[MD5_DIGEST_LENGTH];

    md5Init(&ctx);
    md5Update(&ctx, prefix, strlen(prefix));
    md5Update(&ctx, phrase, strlen(phrase));
    md5Update(&ctx, suffix, strlen(suffix));
    md5Final(&ctx, digest);

    memcpy(uid, digest, ELRS_UID_LENGTH);
}

#endif // USE_RX_EXPRESSLRS_BIND_PHRASE
