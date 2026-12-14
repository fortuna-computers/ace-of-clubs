// ping's logic without I/O: checksum, echo requests, replies, statistics
// (task 8.14). Host-tested (test/test_ping.c).
#pragma once

#include <stddef.h>
#include <stdint.h>

#define PING_ICMP_HEADER 8
#define PING_DATA_MAX    1472   // fills one Ethernet frame for IPv4
#define PING_TABLE       64     // send times kept, by seq % PING_TABLE

// Internet checksum (RFC 1071) of len bytes, as it goes on the wire in
// host order of the two bytes (store it big-endian).
uint16_t ping_checksum(const uint8_t *data, size_t len);

// Build an echo request (ICMP header, then data_size pattern bytes i & 0xff)
// into buf (PING_ICMP_HEADER + data_size bytes). For IPv4 the checksum is
// filled in; for IPv6 it is left 0 (lwIP fills it). Returns the length.
size_t ping_build_request(uint8_t *buf, int v6, uint16_t id, uint16_t seq, size_t data_size);

typedef struct {
    uint16_t seq;
    int ttl;            // IPv4 only; -1 for IPv6
    size_t icmp_len;    // ICMP header and data
    int payload_ok;     // the data is the pattern
} ping_reply_t;

// Look at a packet read from a raw socket: IPv4 includes the IP header,
// IPv6 does not (a 40-byte IPv6 header is skipped if there, and gives the TTL). 1 and *out filled if it is an echo reply with our id;
// 0 for anything else (our own requests on loopback, other pings, errors,
// short packets).
int ping_parse(const uint8_t *pkt, size_t len, int v6, uint16_t id, ping_reply_t *out);

typedef struct {
    unsigned sent, received;
    int64_t min_us, max_us, sum_us;   // of the replies counted
} ping_stats_t;

void ping_stats_reply(ping_stats_t *s, int64_t rtt_us);

// "T packets transmitted, R received, L% packet loss", then (when R > 0)
// "\nround-trip min/avg/max = a/b/c ms". Returns buf.
char *ping_stats_text(const ping_stats_t *s, char *buf, size_t size);

// "12.345" for 12345 microseconds.
char *ping_ms_text(int64_t us, char *buf, size_t size);
