// Optional settings file on the microSD card, /presto-flipper.ini:
//
//   # Wi-Fi network used for the NTP time sync (screen "Heure")
//   wifi_ssid = MyNetwork
//   wifi_password = secret          ; empty or absent: open network
//   wifi_country = FR               ; optional, ISO 3166 code
//   ntp_server = pool.ntp.org       ; optional
//   tz = CET-1CEST,M3.5.0,M10.5.0/3 ; POSIX TZ string, default UTC0
//
// Lines "key = value"; '#' or ';' start a comment (a value cannot contain
// them, except the password, which is read up to the end of the line);
// blanks around keys and values are ignored.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define CONFIG_PATH "/presto-flipper.ini"

typedef struct {
    char wifi_ssid[33];
    char wifi_password[64];
    char wifi_country[3];
    char ntp_server[64];
    char tz[64];
    bool have_ssid; // the NTP sync can be offered
    int bad_lines;  // lines without "key = value"
} config_t;

// Parses the text of the file (no allocation). Unknown keys are ignored;
// returns the number of lines that could not be understood.
int config_parse(const char *text, size_t len, config_t *c);

// Reads the file from the card (mounting it if needed). false if absent or
// unreadable; *c then holds the defaults.
bool config_load(config_t *c);
