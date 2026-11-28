// Prints local-UTC offsets for (tz, utc) pairs read on stdin; tz_test.py
// compares them with Python's zoneinfo.
#include <stdio.h>
#include <string.h>
#include "tz.h"
int main(void) {
    char tzs[64];
    long long t;
    tz_t tz;
    while (scanf("%63s %lld", tzs, &t) == 2) {
        if (!tz_parse(tzs, &tz)) { printf("parse-error\n"); continue; }
        printf("%d %s\n", tz_offset_at(&tz, t), tz_name_at(&tz, t));
    }
    return 0;
}
