/*
 * Definitions and functions for nl80211 based routines.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdbool.h>
#include <time.h>
#include <netinet/ether.h>

#include <netlink/netlink.h>
#include <netlink/cli/addr.h>
#include <netlink/cli/link.h>
/*
 * Use local copy of nl80211.h rather than the one shipped with the distro in
 * /usr/include/linux. There are different versions, local one may be out of date.
 */
#include "nl80211.h"

/*
 * Definitions from linux/ieee80211.h (not necessarily part of distro headers).
 */
#define WLAN_CAPABILITY_ESS  (1 << 0) // Infrastructure mode (AP/ESS).
#define WLAN_CAPABILITY_IBSS (1 << 1) // Ad-hoc mode
/*  A mesh STA sets the ESS and IBSS capability bits to zero.  */
#define WLAN_CAPABILITY_IS_STA_BSS(cap) (!((cap) & (WLAN_CAPABILITY_ESS | WLAN_CAPABILITY_IBSS)))

#define WLAN_CAPABILITY_CF_POLLABLE     (1 << 2) // CF-Pollable
#define WLAN_CAPABILITY_CF_POLL_REQUEST (1 << 3) // CF-Poll Request
#define WLAN_CAPABILITY_PRIVACY         (1 << 4) // Confidentiality required (WEP/WPA{,2,3})
#define WLAN_CAPABILITY_SHORT_PREAMBLE  (1 << 5) // Short Preamble allowed (802.11b/g)
#define WLAN_CAPABILITY_PBCC            (1 << 6) // PBCC modulation allowed
#define WLAN_CAPABILITY_CHANNEL_AGILITY (1 << 7) // Channel Agility in use

/* 802.11h */
#define WLAN_CAPABILITY_SPECTRUM_MGMT   (1 << 8)  // Spectrum Management
#define WLAN_CAPABILITY_QOS             (1 << 9)  // QoS / WMM supported
#define WLAN_CAPABILITY_SHORT_SLOT_TIME (1 << 10) // Short Slot Time in use (802.11g)
#define WLAN_CAPABILITY_APSD            (1 << 11) // Automatic Power Save Delivery (APSD)
#define WLAN_CAPABILITY_RADIO_MEASURE   (1 << 12) // Radio Measurement (802.11k)
#define WLAN_CAPABILITY_DSSS_OFDM       (1 << 13) // DSSS-OFDM
#define WLAN_CAPABILITY_DEL_BACK        (1 << 14) // Delayed Block Ack
#define WLAN_CAPABILITY_IMM_BACK        (1 << 15) // Immediate Block Ack

/*
 * Information ID elements.
 * References denote 802.11-2012 sections, unless otherwise noted.
 */
typedef enum {
    IE_SSID            = 0,  // 8.4.2.2: Identity of ESS or IBSS
    IE_SUPPORTED_RATES = 1,  // 8.4.2.3: Up to 8 supported rates
    IE_FH_PARAM_SET    = 2,  // 8.4.2.4: STA FH PHY synchronization parameters
    IE_DS_PARAM_SET    = 3,  // 8.4.2.5: STA DSSS PHY synchronization parameters
    IE_CF_PARAM_SET    = 4,  // 8.4.2.6: CF parameters for PCF support
    IE_TIM             = 5,  // 8.4.2.7: TIM element (DTIM parameters)
    IE_IBSS            = 6,  // 8.4.2.8: IBSS parameter set
    IE_COUNTRY         = 7,  // 8.4.2.10: Country (PHY regulatory domain)
    IE_FH_PAT_PARAMS   = 8,  // 8.4.2.11: Hopping Pattern parameters
    IE_FH_PAT_TABLE    = 9,  // 8.4.2.12: Hopping Pattern table
    IE_REQUEST         = 10, // 8.4.2.13: Request element (Probe req/resp)
    IE_BSS_LOAD        = 11, // 8.4.2.30: BSS Load (STA population/traffic)
    IE_EDCA_PARAM_SET  = 12, // 8.4.2.31: EDCA Parameter Set (QoS)
    IE_TSPEC           = 13, // 8.4.2.32: TSPEC (QoS traffic expectations)
    IE_TCLAS           = 14, // 8.4.2.33: TCLAS (identifies TS)
    IE_SCHEDULE        = 15, // 8.4.2.36: Schedule announcement
    IE_CHALLENGE_TXT   = 16, // 8.4.2.9: Challenge text

    /* 17-31 reserved */

    IE_PWR_CONSTRAINT   = 32, // 8.4.2.16: Power constraint (max allowed TX power)
    IE_PWR_CAPABILITY   = 33, // 8.4.2.17: Power capability (min/max TX power)
    IE_TPC_REQUEST      = 34, // 8.4.2.18: TPC request  (TX power / link margin)
    IE_TPC_REPORT       = 35, // 8.4.2.19: TPC response (TX power / link margin)
    IE_SUPP_CHANNELS    = 36, // 8.4.2.20: Supported channels (channel subbands)
    IE_CHANNEL_SW_ANN   = 37, // 8.4.2.21: Channel switch announcement
    IE_MEASURE_REQUEST  = 38, // 8.4.2.23: Measurement request
    IE_MEASURE_REPOR    = 39, // 8.4.2.24: Measurement report
    IE_QUIET            = 40, // 8.4.2.25: Quiet interval
    IE_IBSS_DFS         = 41, // 8.4.2.26: IBSS DFS operation parameters
    IE_ERP_INFO         = 42, // 8.4.2.14: ERP data rate / Barker preambles
    IE_TS_DELAY         = 43, // 8.4.2.34: TS Delay (ADDTS response)
    IE_TCLAS_PROCESSING = 44, // 8.4.2.35: TCLAS Processing (ADDTS req/resp)
    IE_HT_CAPABILITIES  = 45, // 8.4.2.58: HT capabilities (declares STA to be HT)
    IE_QOS_CAPABILITY   = 46, // 8.4.2.37: QoS capabilities (at a QoS STA)
    /* 47 reserved */
    IE_RSN = 48, // 8.4.2.27: RSN (authentication / cipher)
    /* 49 reserved */
    IE_EXT_SUPP_RATES    = 50, // 8.4.2.15: Extended Support Rates information
    IE_AP_CHANNEL_REPORT = 51, // 8.4.2.38: AP channel report (likely location of APs)
    IE_NEIGHBOUR_REPORT  = 52, // 8.4.2.39: Neighbour report
    IE_RCPI              = 53, // 8.4.2.40: RCPI (received frame power level)
    IE_MOBILITY_DOMAIN   = 54, // 8.4.2.49: Mobility domain parameters (MDID, FT, ...)
    IE_FAST_BSS_TRANS    = 55, // 8.4.2.50: Fast BSS transition (FTE)
    IE_TIMEOUT_INTERVAL  = 56, // 8.4.2.51: Timeout Interval Element (TIE)
    IE_RIC_DATA_ELEMENT  = 57, // 8.4.2.52: Resource Information (RIC data, RDE)
    IE_DSE_LOCATION      = 58, // 8.4.2.54: DSE registered location (lat/long/alt)
    IE_SUPP_OPER_CLASSES = 59, // 8.4.2.56: Supported (allowed) operating classes
    IE_EXT_CHAN_SWITCH   = 60, // 8.4.2.55: Extended channel switch announcement
    IE_HT_OPERATION      = 61, // 8.4.2.59: HT STA operation element
    IE_SEC_CHAN_OFFSET   = 62, // 8.4.2.22: Secondary channel offset (40Mhz channel)
    IE_BSS_AVG_ACCESS    = 63, // 8.4.2.41: BSS average access delay (BSS load measure)
    IE_ANTENNA           = 64, // 8.4.2.42: Antenna ID element
    IE_RSNI              = 65, // 8.4.2.43: RSNI (received signal-to-noise)
    IE_MEAS_PILOT_TRAN   = 66, // 8.4.2.44: Measure Pilot Transmission
    IE_BSS_ADMN_CAPACITY = 67, // 8.4.2.45: BSS Available Admission Capacity
    IE_BSS_ACCESS_DELAY  = 68, // 8.4.2.46: BSS AC (Access Category) Access Delay field
    IE_TIME_ADVERTISEMT  = 69, // 8.4.2.63: Time advertisement (clock, offset, ...)
    IE_RM_CAPABILITIES   = 70, // 8.4.2.47: Radio measurement capabilities (RM enabled)
    IE_MULTIPLE_BSSID    = 71, // 8.4.2.48: Multiple BSSID indicator
    IE_20_40_COEXISTENCE = 72, // 8.4.2.62: 20/40 STA BSS coexistence in same spectrum
    IE_20_40_INTOL_CHANS = 73, // 8.4.2.60: 20/40 Intolerant channels report
    IE_OBSS_SCAN_PARAMS  = 74, // 8.4.2.61: Overlapping BSS scan (OBSS) parameters
    IE_RIC_DESCRIPTOR    = 75, // 8.4.2.53: RIC descriptor (fast BSS transition)
    IE_MGMT_MIC_ELEM     = 76, // 8.4.2.57: Management MIC element (MME)
    /* 77 unused */
    IE_EVENT_REQUEST     = 78,  // 8.4.2.69: Event request
    IE_EVENT_REPORT      = 79,  // 8.4.2.70: Event report
    IE_DIAGNOSTIC_REQ    = 80,  // 8.4.2.71: Diagnostic request
    IE_DIAGNOSTIC_REP    = 81,  // 8.4.2.72: Diagnostic report
    IE_LOCATION_PARAMS   = 82,  // 8.4.2.73: Location parameters (for location services)
    IE_NON_TRANSM_BSSID  = 83,  // 8.4.2.74: Nontransmitted BSSID Capability
    IE_SSID_LIST         = 84,  // 8.4.2.75: SSID List
    IE_MULTI_BSSID_IDX   = 85,  // 8.4.2.76: Multiple BSSID Index (with DTIM information)
    IE_FMS_DESCRIPTOR    = 86,  // 8.4.2.77: FMS Descriptor (group-addressed BUs)
    IE_FMS_REQUEST       = 87,  // 8.4.2.78: FMS Request (group-addressed frames)
    IE_FMS_RESPONSE      = 88,  // 8.4.2.79: FMS Response (group-addressed frames)
    IE_QOS_TRAFFIC_CAPA  = 89,  // 8.4.2.80: QoS traffic capability information
    IE_BSS_MAX_IDLE_PER  = 90,  // 8.4.2.81: Maximum idle period of a non-AP STA
    IE_TFS_REQUEST       = 91,  // 8.4.2.82: TFS (traffic filters) request
    IE_TFS_RESPONSE      = 92,  // 8.4.2.83: TFS (traffic filters) response
    IE_WNM_SLEEP_MODE    = 93,  // 8.4.2.84: WNM Sleep Mode
    IE_TIM_BROADCAST_REQ = 94,  // 8.4.2.85: Periodic TIM broadcast information request
    IE_TIM_BROADCAST_RES = 95,  // 8.4.2.86: Periodic TIM broadcast information response
    IE_INTERFERENCE_REPT = 96,  // 8.4.2.87: Co-located interference report
    IE_CHANNEL_USAGE     = 97,  // 8.4.2.88: Channel usage (non-infrastructure / off-channel TDLS)
    IE_TIME_ZONE         = 98,  // 8.4.2.89: Local time zone of the AP
    IE_DMS_REQUEST       = 99,  // 8.4.2.90: DMS (group addressed frames) request
    IE_DMS_RESPONSE      = 100, // 8.4.2.91: DMS (group addressed frames) response
    IE_LINK_IDENTIFIER   = 101, // 8.4.2.64: Link identifier (identifies TDLS direct link)
    IE_WAKEUP_SCHEDULE   = 102, // 8.4.2.65: Periodic wakeup schedule (TDLS Peer Power Save Mode)
    /* 103 unused */
    IE_CHAN_SWITCH_TIM   = 104, // 8.4.2.66: Channel Switch time and timeout
    IE_PTI_CONTROL       = 105, // 8.4.2.67: PTI control (traffic buffered at TPU buffer STA)
    IE_TPU_BUFFER_STATUS = 106, // 8.4.2.68: TPU buffer status (traffic buffered at TPU buffer STA)
    IE_INTERWORKING      = 107, // 8.4.2.94: Interworking service capabilities of a STA
    IE_ADVERTISEMT_PROTO = 108, // 8.4.2.95: Advertisement protocol and control
    IE_EXPED_BNDWDTH_REQ = 109, // 8.4.2.96: Expedited bandwidth request (ADDTS request frame)
    IE_QOS_MAP_SET       = 110, // 8.4.2.97: QoS map set (from AP to non-AP STA)
    IE_ROAMING_CONSORTM  = 111, // 8.4.2.98: Roaming consortium (SSP)
    IE_EMERGENCY_ALRT_ID = 112, // 8.4.2.99: Emergency alert identifier (availabe EAS messages)
    IE_MESH_CONFIG       = 113, // 8.4.2.100: Mesh configuration (advertises mesh services)
    IE_MESH_ID           = 114, // 8.4.2.101: Mesh ID (advertises the identification of an MBSS)
    IE_MESH_LINK_REPORT  = 115, // 8.4.2.102: Mesh link report (mesh STA to neighbour peer mesh STA)
    IE_MESH_CONGESTION   = 116, // 8.4.2.103: Mesh congestion notification
    IE_MESH_PEERING_MGMT = 117, // 8.4.2.104: Mesh peering management (with a neighbour mesh STA)
    IE_MESH_CHAN_SWITCH  = 118, // 8.4.2.105: Mesh channel switch (change operating channel / class)
    IE_MESH_AWAKE_WINDOW = 119, // 8.4.2.106: Mesh awake window (beacon frames)
    IE_BEACON_TIMING     = 120, // 8.4.2.107: Beacon timing (of neighbour STAs)
    IE_MCCAOP_SETUP_REQ  = 121, // 8.4.2.108: MCCAOP setup request (MCCAOP reservation)
    IE_MCCAOP_SETUP_RES  = 122, // 8.4.2.109: MCCAOP setup response
    IE_MCCAOP_ADVERTMT   = 123, // 8.4.2.111: MCCAOP advertisement overview (by a mesh STA)
    IE_MCCAOP_TEARDOWN   = 124, // 8.4.2.112: MCCAOP teardown (of MCCAOP reservation)
    IE_GATE_ANNOUNCEMENT = 125, // 8.4.2.113: Mesh Gate Announcement (GANN) in the MBSS
    IE_ROOT_ANNOUNCEMENT = 126, // 8.4.2.114: Mesh Root Announcement (RANN) of root mesh STA
    IE_EXT_CAPABILITIES  = 127, // 8.4.2.29: Extended capabilities information
    /* 128-129 reserved */
    IE_MESH_PATH_REQUEST = 130, // 8.4.2.115: Mesh path request (PREQ)
    IE_MESH_PATH_REPLY   = 131, // 8.4.2.116: Mesh path reply   (PREP)
    IE_MESH_PATH_ERROR   = 132, // 8.4.2.117: Mesh path error   (PERR)
    /* 133-136 reserved */
    IE_MESH_PROXY_PXU    = 137, // 8.4.2.118: Mesh proxy update (PXU)
    IE_MESH_PROXY_PXUC   = 138, // 8.4.2.119: Mesh proxy update confirmation (PXUC)
    IE_MESH_PEERING_AUTH = 139, // 8.4.2.120: Authenticated mesh peering exchange
    IE_MESH_MESSAGE_MIC =
        140, // 8.4.2.121: Mesh message integrity code (MIC) (of peering mgmt frames)
    IE_DESTINATION_URI = 141, // 8.4.2.92: Destination URI (URI/ESS detection interval values)
    IE_U_APSD_COEXIST  = 142, // 8.4.2.93: U-APSD coexistence (duration of requested transmission)

    /* 143-173 reserved */

    IE_MCCAOP_ADV_OVERVW =
        174, // 8.4.2.110: MCCAOP advertisement overview (mesh STA, MCCA information)

    /* 175-220 reserved */

    IE_VENDOR_SPECIFIC = 221, // 8.4.2.28: Vendor specific information (non-standard)

    /* 222-255 reserved */
} ie_id_t;

/*
 * Internal macros.
 */
#define BIT(x) (1ULL << (x)) /* from iw:iw.h */

/* Set to 1 to enable callback debugging */
#define IW_NL_CB_DEBUG 0


/**
 * struct msg_attribute - attributes to nla_put into the message
 * @type:   type of the attribute
 * @len:    attribute length
 * @data:   pointer to data area of length @len
 */
struct msg_attribute {
    int         type;
    size_t      len;
    const void *data;
};

/**
 * struct cmd - represent a single nl80211 command
 * @cmd:      nl80211 command to send via GeNetlink
 * @sk:       netlink socket to be used for this command
 * @flags:    flags to set in the GeNetlink message
 * @hdr_flags:    flags to set in the header of the message
 * @handler:      netlink callback handler
 * @handler_arg:  argument for @handler
 * @msg_args:     additional attributes to pass into message
 * @msg_args_len: number of elements in @msg_args
 */
struct cmd {
    enum nl80211_commands cmd;
    struct nl_sock       *sk;

    int flags, hdr_flags;

    int (*handler)(struct nl_msg *msg, void *arg);
    void *handler_arg;

    struct msg_attribute *msg_args;
    size_t                msg_args_len;
};
extern int handle_cmd(struct cmd *cmd);
extern int handle_interface_cmd(struct cmd *cmd);


/**
 * iw_nl80211_phy - PHY information
 * @retry_short:    short retry limit
 * @retry_long:     long retry limit
 * @bands:      number of bands
 * @rts_threshold:  RTS/CTS handshake frame length threshold (0..65536)
 * @frag_threshold: fragmentation threshold (max frame length, 256..8000)
 */
struct iw_nl80211_phy {
    uint8_t retry_short, retry_long, bands;

    uint32_t rts_threshold, frag_threshold;
};

/**
 * iw_nl80211_ifstat - interface statistics
 * @phy_id: PHY index
 * @ifindex:    ifindex of receiving interface
 * @wdev:   wireless device index
 * @iftype: interface mode (access point ...)
 *
 * @freq:   frequency in MHz
 * @chan_width: channel width
 * @chan_type:  channel type
 * @freq_ctr1:  center frequency #1
 * @freq_ctr2:  center frequency #2
 * @power_save: whether power-saving mode is enabled
 * @tx_power:   TX power in dBm
 * @phy:    PHY information
 */
struct iw_nl80211_ifstat {
    uint32_t phy_id, ifindex, wdev, iftype;

    char ssid[64];

    uint32_t freq, chan_width, chan_type, freq_ctr1, freq_ctr2;

    double tx_power;
    bool   power_save;

    struct iw_nl80211_phy phy;
};
extern void iw_nl80211_getifstat(struct iw_nl80211_ifstat *is);
extern void iw_nl80211_get_phy(struct iw_nl80211_ifstat *ifs);
extern void iw_nl80211_get_power_save(struct iw_nl80211_ifstat *ifs);

/**
 * struct iw_nl80211_survey_data - channel survey data
 * @freq:  channel frequency (only filled in if it is in use)
 * @noise: channel noise in dBm (0 means invalid data)
 *
 * @active:   amount of time that the radio was on
 * @busy:     amount of the time the primary channel was sensed busy
 * @ext_busy: amount of time the extension channel was sensed busy
 * @rx:       amount of time the radio spent receiving data
 * @tx:       amount of time the radio spent transmitting data
 * @scan:     time the radio spent for scan
 */
struct iw_nl80211_survey {
    uint32_t freq;
    int8_t   noise;

    struct time_data_in_milliseconds {
        uint64_t active, busy, ext_busy, rx, tx, scan;
    } time;
};
extern void iw_nl80211_get_survey(struct iw_nl80211_survey *sd);

/*
 * Security flags of a BSS, from its RSN/WPA elements. An RSN element always
 * sets at least one of WPA2/WPA3/OWE (WPA2 by default), and the MFP bits
 * only come with RSN, so flags == 0 means neither RSN nor WPA is present.
 */
enum {
    SEC_WPA1 = 1 << 0, /* WPA1 vendor IE present */
    SEC_WPA2 = 1 << 1,
    SEC_WPA3 = 1 << 2,
    SEC_OWE  = 1 << 3,
    SEC_MFPC = 1 << 4, /* Management Frame Protection Capable */
    SEC_MFPR = 1 << 5, /* Management Frame Protection Required */
};

/**
 * struct iw_nl80211_security - Wi-Fi security parameters parsed from BSS IEs
 * @flags:     SEC_* flags
 * @akm:       Authentication/Key Management suites (e.g. "PSK", "SAE", "802.1X")
 * @pairwise:  pairwise cipher suites (e.g. "CCMP", "CCMP/TKIP")
 * @group:     group cipher suite (e.g. "CCMP", "TKIP")
 */
struct iw_nl80211_security {
    uint8_t flags;
    char    akm[48];
    char    pairwise[48];
    char    group[24];
};
extern void        iw_nl80211_parse_security(struct iw_nl80211_security *sec, const uint8_t *ie,
                                             int ielen);
extern const char *iw_nl80211_sec_protocol(const struct iw_nl80211_security *sec);

/* struct iw_nl80211_linkstat - aggregate link statistics
 * @status:           association status (%nl80211_bss_status)
 * @bssid:            station MAC address
 * @inactive_time:    inactivity in msec
 * @connected_time:   time since last connecting in sec
 * @sample_ts:        monotonic time at which the station info was read
 * @beacon_loss:      count of time beacon loss was detected
 * @rx_bytes/packets: byte/packet counter for RX direction
 * @rx_drop_misc:     packets dropped for unspecified reasons
 * @tx_bytes/packets: byte/packet counter for TX direction
 * @tx_retries:       TX retry counter
 * @tx_failed:        TX failure counter
 * @expected_thru:    expected throughput in kB/s
 * @signal:           signal strength in dBm (0 if not present)
 * @signal_avg:       average signal strength in dBm
 * @bss_signal:       signal strength of BSS probe in dBm (or 0)
 * @bss_signal_qual:  unitless signal strength of BSS probe, 0..100
 * @bss_capa:         BSS capability flags
 * @beacon_int:       beacon interval in Time Units of 1024usec
 * @dtim_period:      DTIM period for beaconing
 * @beacon_avg_sig:   average beacon signal (in dBm)
 * @beacons:          number of beacons received
 * @beacon_loss:      count of times beacon loss was detected
 * @tx_bitrate:       string describing current TX bitrate
 * @rx_bitrate:       string describing current RX bitrate
 * @cts_protection:   whether CTS protection is set
 * @long_preamble:    whether using long or short preamble
 * @short_slot_time:  whether short slots are enabled
 * @wme:              Wireless Multimedia Extensions / Wi-Fi Multimedia
 * @mfp:              Management Frame Protection
 * @tdls:             Tunneled Direct Link Setup
 * @survey:           channel survey data (where present)
 * @security:         Wi-Fi security parameters of associated BSS
 */
struct iw_nl80211_linkstat {
    uint32_t          status;
    struct ether_addr bssid;
    /*
     * Station details (not always filled in):
     */
    uint32_t inactive_time;
    uint32_t connected_time;

    struct timespec sample_ts;
    uint64_t        rx_bytes;
    uint32_t        rx_packets;
    uint64_t        rx_drop_misc;

    uint64_t tx_bytes;
    uint32_t tx_packets;
    uint32_t tx_retries;
    uint32_t tx_failed;

    uint32_t expected_thru;
    int8_t   signal;
    int8_t   signal_avg;

    int8_t   bss_signal;
    uint8_t  bss_signal_qual;
    uint16_t bss_capa;

    uint16_t beacon_int;
    uint8_t  dtim_period;
    uint8_t  beacon_avg_sig;
    uint64_t beacons;
    uint32_t beacon_loss;

    char tx_bitrate[100];
    char rx_bitrate[100];

    bool cts_protection:1;
    bool long_preamble:1;
    bool short_slot_time:1;
    bool wme:1;
    bool mfp:1;
    bool tdls:1;

    /*
     * Channel survey data (requires suitable card, e.g. ath9k).
     */
    struct iw_nl80211_survey survey;

    /* Security parameters (only if BSS is associated). */
    struct iw_nl80211_security security;
};
extern void iw_nl80211_get_linkstat(struct iw_nl80211_linkstat *ls);
extern void iw_cache_update(struct iw_nl80211_linkstat *ls);

/* Indicate whether @ls contains usable channel survey data */
static inline bool iw_nl80211_have_survey_data(struct iw_nl80211_linkstat *ls)
{
    return ls->survey.freq != 0 && ls->survey.noise != 0;
}

/**
 * struct iw_nl80211_reg - regulatory domain information
 * @region:  regulatory DFS region (%nl80211_dfs_regions or -1)
 * @country: two-character country code
 */
struct iw_nl80211_reg {
    int  region;
    char country[3];
};
extern void iw_nl80211_getreg(struct iw_nl80211_reg *ir);
extern void print_ssid_escaped(char *buf, const size_t buflen, const uint8_t *data,
                               const size_t datalen);

/*
 * Multicast event handling (taken from iw:event.c and iw:scan.c)
 */
/**
 * struct wait_event - wait for arrival of a specified message
 * @cmds:   array of GeNetlink commands (>0) to match
 * @n_cmds: length of @cmds
 * @cmd:    matched element of @cmds (if message arrived), else 0
 */
struct wait_event {
    const uint32_t *cmds;
    uint8_t         n_cmds;
    uint32_t        cmd;
};
extern struct nl_sock *alloc_nl_mcast_sk(const char *grp);

/*
 * utils.c
 */
extern bool ether_addr_is_zero(const struct ether_addr *ea);

/*
 * (Ge)Netlink and nl80211 Internals
 */
// stolen from iw:station.c
enum plink_state {
    LISTEN,
    OPN_SNT,
    OPN_RCVD,
    CNF_RCVD,
    ESTAB,
    HOLDING,
    BLOCKED
};

/* Predefined handlers, stolen from iw:iw.c */
static inline int error_handler(struct sockaddr_nl __attribute__((unused)) * nla,
                                struct nlmsgerr *err, void *arg)
{
    int *ret = arg;
    *ret     = err->error;
    return NL_STOP;
}

static inline int finish_handler(struct nl_msg __attribute__((unused)) * msg, void *arg)
{
    int *ret = arg;
    *ret     = 0;
    return NL_SKIP;
}

static inline int ack_handler(struct nl_msg __attribute__((unused)) * msg, void *arg)
{
    int *ret = arg;
    *ret     = 0;
    return NL_STOP;
}

static inline int no_seq_check(struct nl_msg __attribute__((unused)) * msg,
                               void __attribute__((unused)) * arg)
{
    return NL_OK;
}
