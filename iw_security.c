/*
 * Parsing of the RSN and WPA elements: security protocol, AKM and cipher suites.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "wavemon.h"
#include <stdio.h>
#include <string.h>

#include "iw_nl80211.h"

/* Organisationally Unique Identifiers (OUIs) of the cipher and AKM suites. */
static const uint8_t ieee80211_oui[3] = { 0x00, 0x0f, 0xac }; /* IEEE 802.11 (RSN) */
static const uint8_t ms_oui[3]        = { 0x00, 0x50, 0xf2 }; /* Microsoft (WPA) */
static const uint8_t wfa_oui[3]       = { 0x50, 0x6f, 0x9a }; /* Wi-Fi Alliance */

// Microsoft WPA OUI 00:50:F2:01.
// https://www.wi-fi.org/system/files/WPA_80211_v3_1_090922.pdf
static const uint8_t ms_oui_type[4] = { 0x00, 0x50, 0xf2, 0x01 };

/* Append " tok" to @buf, or "tok" if @buf is empty; truncates safely. */
static void append_token(char *buf, size_t buflen, const char *tok)
{
    size_t len = strlen(buf);

    snprintf(buf + len, buflen - len, "%s%s", len ? " " : "", tok);
}

static const char *cipher_suite_name(const uint8_t *data, char *buf, size_t buflen)
{
    if (memcmp(data, ms_oui, 3) == 0) {
        switch (data[3]) {
        case 0:
            return "Use group cipher suite";
        case 1:
            return "WEP-40";
        case 2:
            return "TKIP";
        case 4:
            return "CCMP";
        case 5:
            return "WEP-104";
        }
    } else if (memcmp(data, ieee80211_oui, 3) == 0) {
        switch (data[3]) {
        case 0:
            return "Use group cipher suite";
        case 1:
            return "WEP-40";
        case 2:
            return "TKIP";
        case 4:
            return "CCMP";
        case 5:
            return "WEP-104";
        case 6:
            return "AES-128-CMAC";
        case 7:
            return "NO-GROUP";
        case 8:
            return "GCMP";
        case 9:
            return "GCMP-256";
        case 10:
            return "CCMP-256";
        case 11:
            return "BIP-GMAC-128";
        case 12:
            return "BIP-GMAC-256";
        case 13:
            return "BIP-CMAC-256";
        }
    }
    snprintf(buf, buflen, "%02X-%02X-%02X:%u", data[0], data[1], data[2], data[3]);
    return buf;
}

/* Return the Authentication and Key Management (AKM) suite name and set @flags. */
static const char *akm_suite_name(const uint8_t *data, unsigned *flags, char *buf, size_t buflen)
{
    if (memcmp(data, ms_oui, 3) == 0) {
        switch (data[3]) {
        case 1:
            return "802.1X";
        case 2:
            return "PSK";
        }
    } else if (memcmp(data, ieee80211_oui, 3) == 0) {
        switch (data[3]) {
        case 1:
            *flags |= SEC_WPA2;
            return "802.1X";
        case 2:
            *flags |= SEC_WPA2;
            return "PSK";
        case 3:
            *flags |= SEC_WPA2;
            return "FT/802.1X";
        case 4:
            *flags |= SEC_WPA2;
            return "FT/PSK";
        case 5:
            *flags |= SEC_WPA2;
            return "802.1X/SHA-256";
        case 6:
            *flags |= SEC_WPA2;
            return "PSK/SHA-256";
        case 7:
            return "TDLS"; // Tunneled Direct Link Setup.
        case 8:
            *flags |= SEC_WPA3;
            return "SAE";
        case 9:
            *flags |= SEC_WPA3;
            return "FT/SAE";
        case 10:
            return "APPeerKey"; // Legacy/Unused.
        case 11:
            *flags |= SEC_WPA3;
            return "802.1X/Suite-B";
        case 12:
            *flags |= SEC_WPA3;
            return "802.1X/Suite-B-192";
        case 13:
            *flags |= SEC_WPA3;
            return "FT/802.1X/Suite-B-192";
        case 14:
            *flags |= SEC_WPA2;
            return "FILS/SHA-256";
        case 15:
            *flags |= SEC_WPA2;
            return "FILS/SHA-384";
        case 16:
            *flags |= SEC_WPA2;
            return "FT/FILS/SHA-256";
        case 17:
            *flags |= SEC_WPA2;
            return "FT/FILS/SHA-384";
        case 18:
            *flags |= SEC_OWE;
            return "OWE";
        case 19:
            *flags |= SEC_WPA2;
            return "FT/PSK/SHA-384";
        case 20:
            *flags |= SEC_WPA2;
            return "PSK/SHA-384";
        case 21:
            return "PASN"; // Preassociation Security Negotiation.
        case 22:
            *flags |= SEC_WPA3;
            return "FT/802.1X/SHA-384";
        case 23:
            *flags |= SEC_WPA3;
            return "802.1X/SHA-384";
        case 24:
            *flags |= SEC_WPA3;
            return "SAE-EXT-KEY";
        case 25:
            *flags |= SEC_WPA3;
            return "FT/SAE-EXT-KEY"; // Wi-Fi 7.
        }
    } else if (memcmp(data, wfa_oui, 3) == 0) {
        switch (data[3]) {
        case 1:
            return "OSEN";
        case 2:
            *flags |= SEC_WPA3;
            return "DPP";
        default:
            snprintf(buf, buflen, "WFA-%u", data[3]);
            return buf;
        }
    }

    snprintf(buf, buflen, "%02X-%02X-%02X:%u", data[0], data[1], data[2], data[3]);
    return buf;
}

/*
 * Whether the RSN AKM list @akm of @n suites also lists the Fast Transition
 * (802.11r) variant of @suite, e.g. FT/802.1X for 802.1X. APs with fast
 * roaming advertise both, the base suite for clients without FT support.
 * +------+-------------------------+------+-----------------------------+
 * | Base | Name                    | FT   | FT Name                     |
 * +------+-------------------------+------+-----------------------------+
 * |    1 | 802.1X                  |    3 | FT over 802.1X (SHA-256)    |
 * |    2 | PSK                     |    4 | FT over PSK (SHA-256)       |
 * |    5 | 802.1X/SHA-256          |    3 | FT over 802.1X (SHA-256)    |
 * |    6 | PSK/SHA-256             |    4 | FT over PSK (SHA-256)       |
 * |    8 | SAE                     |    9 | FT over SAE                 |
 * |   12 | 802.1X/Suite-B-192      |   13 | FT over 802.1X (Suite-B)    |
 * |   14 | FILS (SHA-256)          |   16 | FT over FILS (SHA-256)      |
 * |   15 | FILS (SHA-384)          |   17 | FT over FILS (SHA-384)      |
 * |   20 | PSK/SHA-384             |   19 | FT over PSK (SHA-384)       |
 * |   23 | 802.1X/SHA-384          |   22 | FT over 802.1X (SHA-384)    |
 * |   24 | SAE-EXT-KEY (Wi-Fi 7)   |   25 | FT over SAE-EXT-KEY         |
 * +------+-------------------------+------+-----------------------------+
 */
static bool akm_has_ft_variant(const uint8_t *akm, size_t n, const uint8_t *suite)
{
    static const uint8_t ft_of[] = {
        [1]  = 3,  // 802.1X
        [2]  = 4,  // PSK
        [5]  = 3,  // 802.1X/SHA-256
        [6]  = 4,  // PSK/SHA-256
        [8]  = 9,  // SAE
        [12] = 13, // 802.1X/Suite-B-192
        [14] = 16, // FILS/SHA-256
        [15] = 17, // FILS/SHA-384
        [20] = 19, // PSK/SHA-384
        [23] = 22, // 802.1X/SHA-384
        [24] = 25, // SAE-EXT-KEY
    };

    if (memcmp(suite, ieee80211_oui, 3) == 0 && suite[3] < sizeof(ft_of) && ft_of[suite[3]]) {
        for (size_t i = 0; i < n; i++, akm += 4) {
            if (memcmp(akm, ieee80211_oui, 3) == 0 && akm[3] == ft_of[suite[3]])
                return true;
        }
    }
    return false;
}

/*
 * Parse an RSN or WPA element body into @sec; return the SEC_WPA2/WPA3/OWE
 * flags implied by the AKM suites.
 */
static unsigned parse_rsn_wpa_body(struct iw_nl80211_security *sec, const uint8_t *data, size_t len,
                                   bool is_rsn)
{
    unsigned flags = 0;
    uint16_t cnt;
    char     tmp[32];
    size_t   pos = 0;

    if (len == 0) { /* Use fallback values. */
        snprintf(sec->group, sizeof(sec->group), "%s", is_rsn ? "CCMP" : "TKIP");
        snprintf(sec->pairwise, sizeof(sec->pairwise), "%s", sec->group);
        snprintf(sec->akm, sizeof(sec->akm), "802.1X");
        goto out;
    }

    /*
     * RSN Body Layout (@data is past the first row, @len accounts for that):
     *
     *  0                   1                   2                   3
     *  0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * | Element ID=48 |    Length     |         Version = 1           |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |                Group Data Cipher Suite (4 bytes)              |
     * |            (e.g. 00-0F-AC : 04 for CCMP-128)                  |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |   Pairwise Suite Count (m)    |   Pairwise Cipher Suite 1 ... |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |       ... Pairwise Cipher Suites (4 * m bytes total)          |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |     AKM Suite Count (n)       |       AKM Suite 1 ...         |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |           ... AKM Suites (4 * n bytes total)                  |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |    RSN Capabilities (2 B)*    |      PMKID Count (k) (2 B)*   |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |           ... PMKID List (16 * k bytes total)*                |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |         Group Management Cipher Suite (4 bytes)*              |
     * |            (e.g. 00-0F-AC : 06 for BIP-CMAC-128)              |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     *
     *  * Optional fields: an AP may stop after any field (as long as the
     *    Element Length reflects it). Multi-byte integer fields (Version,
     *    Counts, RSN Capabilities) are little-endian.
     */

    /* Group Data Cipher Suite (4 bytes) */
    if (pos + 4 > len)
        goto out;
    append_token(sec->group, sizeof(sec->group), cipher_suite_name(data + pos, tmp, sizeof(tmp)));
    pos += 4;

    /* Pairwise Cipher Suite Count (2 bytes) + Suites in 4-byte steps. */
    if (pos + 2 > len)
        goto out;
    cnt = data[pos] | (data[pos + 1] << 8);
    pos += 2;

    for (uint16_t i = 0; i < cnt && pos + 4 <= len; i++, pos += 4) {
        append_token(sec->pairwise, sizeof(sec->pairwise),
                     cipher_suite_name(data + pos, tmp, sizeof(tmp)));
    }

    /* AKM Suite Count (2 bytes) + Suites in 4-byte steps. */
    if (pos + 2 > len)
        goto out;
    cnt = data[pos] | (data[pos + 1] << 8);
    pos += 2;

    size_t avail = (len - pos) / 4;
    if (cnt > avail)
        cnt = avail;

    for (size_t i = 0; i < cnt; i++) {
        const uint8_t *suite = data + pos + i * 4;

        if (!akm_has_ft_variant(data + pos, cnt, suite)) {
            append_token(sec->akm, sizeof(sec->akm),
                         akm_suite_name(suite, &flags, tmp, sizeof(tmp)));
        }
    }
    pos += cnt * 4;

    /* RSN Capabilities (2 bytes) */
    if (is_rsn && pos + 2 <= len) {
        uint16_t caps = data[pos] | (data[pos + 1] << 8);

        if (caps & (1 << 6))
            sec->flags |= SEC_MFPR;
        if (caps & (1 << 7))
            sec->flags |= SEC_MFPC;
    }

out:
    /* RSN without a recognised AKM suite: assume WPA2. */
    if (is_rsn && !flags)
        flags = SEC_WPA2;
    return flags;
}

void iw_nl80211_parse_security(struct iw_nl80211_security *sec, const uint8_t *ie, int ielen)
{
    const uint8_t *rsn = NULL, *wpa = NULL;
    size_t         rsn_len = 0, wpa_len = 0;

    memset(sec, 0, sizeof(*sec));

    while (ie && ielen >= 2 && ielen >= ie[1] + 2) {
        const ie_id_t  id      = (ie_id_t)ie[0];
        const uint8_t  len     = ie[1];
        const uint8_t *payload = ie + 2;

        switch (id) {
        case IE_RSN:
            // Decode low/high byte of payload as RSN version, which must be 1.
            if (len >= 2 && (payload[0] | (payload[1] << 8)) == 1) {
                rsn     = payload + 2;
                rsn_len = len - 2; /* Minus 2 version bytes. */
            }
            break;
        case IE_VENDOR_SPECIFIC:
            // WPA OUI with version 00:50:F2:01 is inserted before version field.
            // Parsing of RSN version field is then as above.
            if (len >= 6 && memcmp(payload, ms_oui_type, 4) == 0 &&
                (payload[4] | (payload[5] << 8)) == 1) {
                sec->flags |= SEC_WPA1;
                wpa     = payload + 6;
                wpa_len = len - 6; /* Minus 2 version + 4 ms_oui_type bytes. */
            }
            break;
        default: /* ignored */
            break;
        }

        ielen -= len + 2;
        ie += len + 2;
    }

    /*
     * A mixed WPA/WPA2 BSS advertises both elements; show the suites of RSN,
     * which any WPA2-capable client uses, and those of WPA only without RSN.
     */
    if (rsn)
        sec->flags |= parse_rsn_wpa_body(sec, rsn, rsn_len, true);
    else if (wpa)
        sec->flags |= parse_rsn_wpa_body(sec, wpa, wpa_len, false);
}

/*
 * Protocol of @sec. OWE is a pure mode and never mixed with WPA/WPA2/WPA3,
 * so it takes precedence. Otherwise pure modes WPA1, WPA2, WPA3; and mixed
 * modes WPA1/WPA2 and WPA2/WPA3. Rare WPA1/WPA2/WPA3 is shown as WPA2/WPA3.
 * (Wi-Fi Alliance forbids TKIP/WPA1 alongside WPA3.)
 */
const char *iw_nl80211_sec_protocol(const struct iw_nl80211_security *sec)
{
    if (sec->flags & SEC_OWE)
        return "OWE";
    if (sec->flags & SEC_WPA3)
        return sec->flags & SEC_WPA2 ? "WPA2/WPA3" : "WPA3";
    if (sec->flags & SEC_WPA2)
        return sec->flags & SEC_WPA1 ? "WPA1/WPA2" : "WPA2";
    if (sec->flags & SEC_WPA1)
        return "WPA";

    /* Without RSN/WPA elements (sec->flags == 0) it is WEP or open: see the
     * BSS capability. */
    return "WEP or Open";
}
