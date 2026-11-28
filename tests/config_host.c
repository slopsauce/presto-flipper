// config_parse() cases. Prints "config: ok" or the failing case.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#define CHECK(c) do { if (!(c)) { printf("config FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
int main(void) {
    config_t c;
    const char *a = "\xEF\xBB\xBF# comment\r\n  wifi_ssid =  My Net  \r\nwifi_password= p#ss;word \n"
                    "tz = CET-1CEST,M3.5.0,M10.5.0/3 ; Paris\nntp_server=\nwifi_country = FR\nbogus line\nunknown = 1\n";
    int err = config_parse(a, strlen(a), &c);
    CHECK(err == 1);
    CHECK(!strcmp(c.wifi_ssid, "My Net"));
    CHECK(!strcmp(c.wifi_password, "p#ss;word"));
    CHECK(!strcmp(c.tz, "CET-1CEST,M3.5.0,M10.5.0/3"));
    CHECK(!strcmp(c.ntp_server, "pool.ntp.org")); // empty value keeps the default
    CHECK(!strcmp(c.wifi_country, "FR"));
    CHECK(c.have_ssid);
    CHECK(config_parse("", 0, &c) == 0 && !c.have_ssid && !strcmp(c.tz, "UTC0"));
    char long_ssid[200] = "wifi_ssid=";
    memset(long_ssid + 10, 'x', 100);
    config_parse(long_ssid, strlen(long_ssid), &c);
    CHECK(strlen(c.wifi_ssid) == 32);
    const char *b = "wifi_ssid=Net"; // no final newline
    config_parse(b, strlen(b), &c);
    CHECK(!strcmp(c.wifi_ssid, "Net"));
    CHECK(c.bad_lines == 0);
    const char *bad = "wifi_ssid=Net\nwifi password secret\n";
    CHECK(config_parse(bad, strlen(bad), &c) == 1 && c.bad_lines == 1);
    printf("config: ok\n");
    return 0;
}
