#include "ntp.h"

#include <stdio.h>
#include <string.h>

#include "lwip/dns.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"
#include "pico/cyw43_arch.h"
#include "pico/rand.h"
#include "pico/stdlib.h"

#define NTP_PORT 123
#define NTP_LEN 48
#define NTP_UNIX_EPOCH 2208988800ll
#define SAMPLES 5
#define MIN_SAMPLES 3
#define SAMPLE_GAP_MS 2000
#define REPLY_TIMEOUT_MS 1500
#define MAX_DELAY_US 500000

static volatile bool dns_done, reply_done;
static ip_addr_t server;
static bool dns_ok;
static uint8_t reply[NTP_LEN];
static uint64_t reply_at;
static uint8_t nonce[8];

static void dns_cb(const char *name, const ip_addr_t *addr, void *arg) {
    (void)name;
    // ignore answers to an abandoned lookup
    if ((uintptr_t)arg != *(volatile uintptr_t *)nonce) return;
    dns_ok = addr != NULL;
    if (addr) server = *addr;
    dns_done = true;
}

static void recv_cb(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port) {
    uint64_t now = time_us_64();
    (void)arg;
    (void)pcb;
    // the echoed originate timestamp must match our random nonce
    if (!reply_done && port == NTP_PORT && ip_addr_cmp(addr, &server) && p->tot_len >= NTP_LEN) {
        uint8_t b[NTP_LEN];
        pbuf_copy_partial(p, b, NTP_LEN, 0);
        if (!memcmp(b + 24, nonce, 8)) {
            memcpy(reply, b, NTP_LEN);
            reply_at = now;
            reply_done = true;
        }
    }
    pbuf_free(p);
}

static bool wait_flag(volatile bool *flag, uint32_t ms, void (*idle)(void)) {
    absolute_time_t end = make_timeout_time_ms(ms);
    while (!*flag) {
        if (time_reached(end)) return false;
        idle();
        sleep_ms(1);
    }
    return true;
}

static int64_t ntp_to_unix_us(const uint8_t *p) {
    uint32_t sec = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
    uint32_t frac = (uint32_t)p[4] << 24 | p[5] << 16 | p[6] << 8 | p[7];
    int64_t s = sec;
    if (sec < 0x80000000u) s += 0x100000000ll;     // NTP era 1 (2036 onwards)
    return (s - NTP_UNIX_EPOCH) * 1000000 + (int64_t)(((uint64_t)frac * 1000000) >> 32);
}

bool ntp_query(const char *host, ntp_result_t *out, void (*idle)(void)) {
    uintptr_t id = get_rand_32();
    memcpy(nonce, &id, sizeof id);
    dns_done = false;
    cyw43_arch_lwip_begin();
    err_t err = dns_gethostbyname(host, &server, dns_cb, (void *)id);
    cyw43_arch_lwip_end();
    if (err == ERR_INPROGRESS) {
        if (!wait_flag(&dns_done, 10000, idle) || !dns_ok) err = ERR_VAL;
        else err = ERR_OK;
    }
    if (err != ERR_OK) {
        printf("ntp: DNS lookup of %s failed\n", host);
        return false;
    }
    printf("ntp: %s -> %s\n", host, ipaddr_ntoa(&server));

    cyw43_arch_lwip_begin();
    struct udp_pcb *pcb = udp_new_ip_type(IPADDR_TYPE_V4);
    if (pcb) udp_recv(pcb, recv_cb, NULL);
    cyw43_arch_lwip_end();
    if (!pcb) return false;

    out->samples = 0;
    for (int i = 0; i < SAMPLES; i++) {
        if (i) {
            absolute_time_t next = make_timeout_time_ms(SAMPLE_GAP_MS);
            while (!time_reached(next)) {
                idle();
                sleep_ms(5);
            }
        }
        uint32_t r[2] = {get_rand_32(), get_rand_32()};
        uint64_t t1 = 0;
        cyw43_arch_lwip_begin();
        struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, NTP_LEN, PBUF_RAM);
        if (p) {
            uint8_t *q = p->payload;
            memcpy(nonce, r, 8);
            reply_done = false;
            memset(q, 0, NTP_LEN);
            q[0] = 0x23;                    // LI 0, version 4, client
            memcpy(q + 40, nonce, 8);       // transmit timestamp, echoed back
            t1 = time_us_64();
            if (udp_sendto(pcb, p, &server, NTP_PORT) != ERR_OK) t1 = 0;
            pbuf_free(p);
        }
        cyw43_arch_lwip_end();
        if (!t1 || !wait_flag(&reply_done, REPLY_TIMEOUT_MS, idle)) {
            printf("ntp: sample %d no reply\n", i);
            continue;
        }
        int li = reply[0] >> 6, mode = reply[0] & 7, stratum = reply[1];
        if (li == 3 || mode != 4 || stratum < 1 || stratum > 15) {
            printf("ntp: sample %d rejected (li=%d mode=%d stratum=%d)\n", i, li, mode, stratum);
            continue;
        }
        int64_t t2 = ntp_to_unix_us(reply + 32), t3 = ntp_to_unix_us(reply + 40);
        int64_t delay = (int64_t)(reply_at - t1) - (t3 - t2);
        int64_t offset = ((t2 - (int64_t)t1) + (t3 - (int64_t)reply_at)) / 2;
        if (delay < 0 || delay > MAX_DELAY_US || t3 < 1767225600000000ll /* 2026 */) {
            printf("ntp: sample %d rejected (delay %lld us)\n", i, delay);
            continue;
        }
        printf("ntp: sample %d stratum %d rtt %lld us\n", i, stratum, delay);
        if (!out->samples++ || delay < out->delay_us) {
            out->delay_us = delay;
            out->offset_us = offset;
        }
    }

    cyw43_arch_lwip_begin();
    udp_remove(pcb);
    cyw43_arch_lwip_end();
    return out->samples >= MIN_SAMPLES;
}
