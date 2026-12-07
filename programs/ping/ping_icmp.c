#include "ping_icmp.h"

#include <stdio.h>

#define ICMP_ECHO_REPLY    0
#define ICMP_ECHO_REQUEST  8
#define ICMP6_ECHO_REQUEST 128
#define ICMP6_ECHO_REPLY   129
#define IP_HEADER_MIN      20
#define IP6_HEADER         40

uint16_t ping_checksum(const uint8_t *data, size_t len)
{
    uint32_t sum = 0;
    for (; len > 1; data += 2, len -= 2)
        sum += (uint32_t)(data[0] << 8 | data[1]);
    if (len == 1)
        sum += (uint32_t)data[0] << 8;
    while (sum >> 16)
        sum = (sum & 0xffff) + (sum >> 16);
    return (uint16_t)~sum;
}

size_t ping_build_request(uint8_t *buf, int v6, uint16_t id, uint16_t seq, size_t data_size)
{
    buf[0] = v6 ? ICMP6_ECHO_REQUEST : ICMP_ECHO_REQUEST;
    buf[1] = 0;
    buf[2] = buf[3] = 0;
    buf[4] = (uint8_t)(id >> 8);
    buf[5] = (uint8_t)id;
    buf[6] = (uint8_t)(seq >> 8);
    buf[7] = (uint8_t)seq;
    for (size_t i = 0; i < data_size; i++)
        buf[PING_ICMP_HEADER + i] = (uint8_t)i;
    size_t len = PING_ICMP_HEADER + data_size;
    if (!v6) {
        uint16_t sum = ping_checksum(buf, len);
        buf[2] = (uint8_t)(sum >> 8);
        buf[3] = (uint8_t)sum;
    }
    return len;
}

int ping_parse(const uint8_t *pkt, size_t len, int v6, uint16_t id, ping_reply_t *out)
{
    int ttl = -1;
    if (!v6) {
        if (len < IP_HEADER_MIN || (pkt[0] >> 4) != 4)
            return 0;
        size_t ihl = (size_t)(pkt[0] & 0x0f) * 4;
        if (ihl < IP_HEADER_MIN || len < ihl)
            return 0;
        ttl = pkt[8];
        pkt += ihl;
        len -= ihl;
    }
    // lwIP may leave the 40-byte IPv6 header on (the byte can't be an ICMPv6
    // type we want: those are 128 and 129).
    if (v6 && len >= IP6_HEADER && (pkt[0] >> 4) == 6 && pkt[6] == 58) {
        ttl = pkt[7];
        pkt += IP6_HEADER;
        len -= IP6_HEADER;
    }
    if (len < PING_ICMP_HEADER || pkt[0] != (v6 ? ICMP6_ECHO_REPLY : ICMP_ECHO_REPLY) || pkt[1] != 0)
        return 0;
    if ((uint16_t)(pkt[4] << 8 | pkt[5]) != id)
        return 0;
    out->seq = (uint16_t)(pkt[6] << 8 | pkt[7]);
    out->ttl = ttl;
    out->icmp_len = len;
    out->payload_ok = 1;
    for (size_t i = PING_ICMP_HEADER; i < len; i++)
        if (pkt[i] != (uint8_t)(i - PING_ICMP_HEADER))
            out->payload_ok = 0;
    return 1;
}

void ping_stats_reply(ping_stats_t *s, int64_t rtt_us)
{
    if (s->received == 0 || rtt_us < s->min_us)
        s->min_us = rtt_us;
    if (s->received == 0 || rtt_us > s->max_us)
        s->max_us = rtt_us;
    s->sum_us += rtt_us;
    s->received++;
}

char *ping_ms_text(int64_t us, char *buf, size_t size)
{
    snprintf(buf, size, "%d.%03d", (int)(us / 1000), (int)(us % 1000));
    return buf;
}

char *ping_stats_text(const ping_stats_t *s, char *buf, size_t size)
{
    unsigned loss = s->sent == 0 ? 0 : (unsigned)((s->sent - s->received) * 100ULL / s->sent);
    int n = snprintf(buf, size, "%u packets transmitted, %u received, %u%% packet loss", s->sent,
                     s->received, loss);
    if (s->received > 0 && n > 0 && (size_t)n < size) {
        char a[24], b[24], c[24];
        snprintf(buf + n, size - (size_t)n, "\nround-trip min/avg/max = %s/%s/%s ms",
                 ping_ms_text(s->min_us, a, sizeof a),
                 ping_ms_text(s->sum_us / s->received, b, sizeof b),
                 ping_ms_text(s->max_us, c, sizeof c));
    }
    return buf;
}
