/*
 * Scan-related definitions.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "iw_if.h"
#include "iw_nl80211.h"

/*
 *  Organization of scan results
 */
/**
 * struct scan_entry  -  Representation of a single scan result.
 * @ap_addr:         MAC address
 * @essid:       station SSID (may be empty)
 * @freq:        frequency in MHz
 * @chan:        channel corresponding to @freq (where applicable)
 * @has_key:         whether using encryption or not
 * @ht_capable:      whether this is an HT station
 * @rm_enabled:      whether Radio Measurement is enabled
 * @mesh_enabled:    whether station advertises mesh services
 * @last_seen:       time station was last seen (in seconds)
 * @tsf:         value of the Timing Synchronisation Function counter
 * @bss_signal:      signal strength of BSS probe in dBm (or 0)
 * @bss_signal_qual: unitless signal strength of BSS probe, 0..100
 * @bss_capa:        BSS capability flags
 * @bss_sta_count:   BSS station count
 * @bss_chan_usage:  BSS channel utilisation
 * @sec:             Wi-Fi security parameters
 */
struct scan_entry {
    struct ether_addr ap_addr;
    char              essid[MAX_ESSID_LEN + 2];
    uint32_t          freq;
    int               chan;
    bool              has_key:1;
    bool              ht_capable:1;
    bool              rm_enabled:1;
    bool              mesh_enabled:1;

    uint32_t last_seen;
    uint64_t tsf;

    int8_t   bss_signal;
    uint8_t  bss_signal_qual;
    uint16_t bss_capa;
    uint8_t  bss_sta_count;
    uint8_t  bss_chan_usage;

    struct iw_nl80211_security sec;

    struct scan_entry *next;
};
extern void sort_scan_list(struct scan_entry **headp);

/**
 * struct cnt - count frequency of integer numbers
 * @val:    value to count
 * @count:  how often @val occurs
 */
struct cnt {
    int val;
    int count;
};

/**
 * struct scan_result - Structure to aggregate all collected scan data.
 * @head:      begin of scan_entry list (may be NULL)
 * @msg:       error message, if any
 * @max_essid_len: maximum ESSID-string length (up to %MAX_ESSID_LEN)
 * @channel_stats: array of channel statistics entries
 * @num.total:     number of entries in list starting at @head
 * @num.open:      number of open entries among @num.total
 * @num.hidden:    number of entries with hidden ESSIDs among @num.total
 * @num.two_gig:   number of 2.4GHz stations among @num.total
 * @num.five_gig:  number of 5 GHz stations among @num.total
 * @num.ch_stats:  length of @channel_stats array
 * @mutex:         protects against concurrent consumer/producer access
 */
struct scan_result {
    struct scan_entry *head;
    char               msg[128];
    uint16_t           max_essid_len;
    struct cnt        *channel_stats;
    struct assorted_numbers {
        uint16_t entries, open, hidden, two_gig, five_gig;
/* Maximum number of 'top' statistics entries. */
#define MAX_CH_STATS 3
        size_t ch_stats;
    } num;
    pthread_mutex_t mutex;
};

extern void *do_scan(void *sr_ptr);
