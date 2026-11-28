#include "wifi_ntp.h"

#include <stdio.h>
#include <string.h>

#include "clock.h"
#include "lwip/dns.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"
#include "pico/cyw43_arch.h"
#include "sntp.h"
#include "util.h"

#define CONNECT_TIMEOUT_MS 20000
#define DNS_TIMEOUT_MS 5000
#define SAMPLES 4
#define SAMPLE_GAP_MS 250
#define LAST_REPLY_WAIT_MS 1000

static ntp_state_t state;
static char message[96];
static uint32_t phase_ms, next_send_ms;
static char server[64];
static ip_addr_t server_ip;
static bool dns_done, dns_ok;
static struct udp_pcb *pcb;
static uint64_t sent_us[SAMPLES];
static int sent, attempts;
static sntp_sample_t samples[SAMPLES];
static int got;

ntp_state_t ntp_sync_state(void) { return state; }
bool ntp_sync_busy(void) { return state >= NTP_CONNECTING && state <= NTP_QUERYING; }
const char *ntp_sync_message(void) { return message; }

static void stop_wifi(void) {
    cyw43_arch_lwip_begin();
    if (pcb) {
        udp_remove(pcb);
        pcb = NULL;
    }
    cyw43_arch_lwip_end();
    cyw43_arch_disable_sta_mode(); // leave the network, radio back to BLE only
}

static void fail(const char *msg) {
    stop_wifi();
    snprintf(message, sizeof message, "%s", msg);
    state = NTP_FAILED;
    printf("ntp: %s\n", msg);
}

static void on_dns(const char *name, const ip_addr_t *ip, void *arg) {
    (void)name, (void)arg;
    if (ip) server_ip = *ip;
    dns_ok = ip != NULL;
    dns_done = true;
}

static void on_reply(void *arg, struct udp_pcb *p, struct pbuf *b, const ip_addr_t *addr, u16_t port) {
    (void)arg, (void)p;
    uint64_t t4 = time_us_64();
    uint8_t pkt[SNTP_LEN];
    if (port == SNTP_PORT && ip_addr_cmp(addr, &server_ip) && b->tot_len == SNTP_LEN &&
        pbuf_copy_partial(b, pkt, SNTP_LEN, 0) == SNTP_LEN) {
        // Match the reply to one of our requests by its cookie.
        for (int i = 0; i < sent && got < SAMPLES; i++)
            if (sntp_parse_reply(pkt, sent_us[i], t4, &samples[got])) {
                got++;
                break;
            }
    }
    pbuf_free(b);
}

static void send_request(void) {
    uint8_t pkt[SNTP_LEN];
    uint64_t t1 = time_us_64();
    sntp_build_request(pkt, t1);
    cyw43_arch_lwip_begin();
    struct pbuf *b = pbuf_alloc(PBUF_TRANSPORT, SNTP_LEN, PBUF_RAM);
    if (b) {
        memcpy(b->payload, pkt, SNTP_LEN);
        if (udp_sendto(pcb, b, &server_ip, SNTP_PORT) == ERR_OK) sent_us[sent++] = t1;
        pbuf_free(b);
    }
    cyw43_arch_lwip_end();
}

bool ntp_sync_start(const config_t *c, uint32_t now) {
    if (ntp_sync_busy()) return false;
    snprintf(server, sizeof server, "%s", c->ntp_server);
    sent = got = attempts = 0;
    dns_done = dns_ok = false;
    cyw43_arch_enable_sta_mode();
    uint32_t auth = c->wifi_password[0] ? CYW43_AUTH_WPA2_MIXED_PSK : CYW43_AUTH_OPEN;
    if (cyw43_arch_wifi_connect_async(c->wifi_ssid, c->wifi_password[0] ? c->wifi_password : NULL, auth)) {
        fail("Wi-Fi : échec au démarrage");
        return true;
    }
    snprintf(message, sizeof message, "Connexion à %s…", c->wifi_ssid);
    state = NTP_CONNECTING;
    phase_ms = now;
    return true;
}

void ntp_sync_tick(uint32_t now) {
    switch (state) {
    case NTP_CONNECTING: {
        int st = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
        if (st == CYW43_LINK_UP) {
            snprintf(message, sizeof message, "Recherche de %s…", server);
            state = NTP_RESOLVING;
            phase_ms = now;
            cyw43_arch_lwip_begin();
            err_t e = dns_gethostbyname(server, &server_ip, on_dns, NULL);
            cyw43_arch_lwip_end();
            if (e == ERR_OK) dns_done = dns_ok = true;
            else if (e != ERR_INPROGRESS) fail("DNS : requête impossible");
        } else if (st == CYW43_LINK_NONET) {
            fail("Wi-Fi : réseau introuvable");
        } else if (st == CYW43_LINK_BADAUTH) {
            fail("Wi-Fi : mot de passe refusé");
        } else if (st == CYW43_LINK_FAIL) {
            fail("Wi-Fi : connexion refusée");
        } else if (ms_since(now, phase_ms) > CONNECT_TIMEOUT_MS) {
            fail(st == CYW43_LINK_NOIP ? "Wi-Fi : pas d'adresse IP (DHCP)" : "Wi-Fi : délai dépassé");
        }
        break;
    }
    case NTP_RESOLVING:
        if (dns_done && !dns_ok) {
            fail("DNS : serveur NTP introuvable");
        } else if (dns_done) {
            cyw43_arch_lwip_begin();
            pcb = udp_new_ip_type(IPADDR_TYPE_ANY);
            if (pcb) udp_recv(pcb, on_reply, NULL);
            cyw43_arch_lwip_end();
            if (!pcb) {
                fail("NTP : mémoire réseau épuisée");
                break;
            }
            snprintf(message, sizeof message, "Requêtes NTP…");
            state = NTP_QUERYING;
            next_send_ms = now;
        } else if (ms_since(now, phase_ms) > DNS_TIMEOUT_MS) {
            fail("DNS : pas de réponse");
        }
        break;
    case NTP_QUERYING:
        if (attempts < SAMPLES && ms_reached(now, next_send_ms)) {
            send_request();
            attempts++;
            next_send_ms = now + SAMPLE_GAP_MS;
            if (attempts == SAMPLES) phase_ms = now; // then wait for the last replies
        }
        if ((got && got == sent && attempts == SAMPLES) ||
            (attempts == SAMPLES && ms_since(now, phase_ms) > LAST_REPLY_WAIT_MS)) {
            int b = sntp_best(samples, got);
            if (b < 0) {
                fail("NTP : pas de réponse valide");
                break;
            }
            uint32_t err = (uint32_t)(samples[b].delay_us / 2000) + 1;
            clock_set_utc(samples[b].utc_us / 1000, samples[b].t4_us, err);
            stop_wifi();
            snprintf(message, sizeof message, "Synchronisé (%d/%d réponses, ±%lu ms)", got, SAMPLES,
                     (unsigned long)err);
            printf("ntp: %s\n", message);
            state = NTP_DONE;
        }
        break;
    default:
        break;
    }
}
