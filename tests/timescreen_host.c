// The "Heure" screen with simulated NTP and Flipper: before sync, after
// sync, after a measurement (Flipper 37 s behind), and the confirmation.
// Writes ts_*.ppm (hashed by run.sh) and prints the measured offset.
#include <stdio.h>
#include <string.h>
#include "timescreen.h"
#include "clock.h"
#include "config.h"
#include "wifi_ntp.h"
#include "display.h"
#include "buzzer.h"
#include "pico/time.h"
static uint8_t fb[480*480]; static uint32_t pal[256];
uint8_t *display_fb(void){return fb;}
void display_wait_scan_outside(int a,int b){(void)a;(void)b;}
void display_set_palette(uint8_t i,uint32_t c){pal[i]=c;}
void buzzer_play(const note_t *n){(void)n;}
static uint64_t now_us = 5000000;
uint64_t time_us_64(void){return now_us;}
bool config_load(config_t *c){ { const char *t = "wifi_ssid=MaBox\ntz=CET-1CEST,M3.5.0,M10.5.0/3\n"; config_parse(t, strlen(t), c); }; return true; }
static ntp_state_t st = NTP_IDLE; static const char *msg = "";
bool ntp_sync_start(const config_t *c, uint32_t n){(void)c;(void)n; st=NTP_CONNECTING; msg="Connexion à MaBox…"; return true;}
void ntp_sync_tick(uint32_t n){(void)n;}
ntp_state_t ntp_sync_state(void){return st;}
bool ntp_sync_busy(void){return st>=NTP_CONNECTING && st<=NTP_QUERYING;}
const char *ntp_sync_message(void){return msg;}
static bool conn = true; static uint32_t ids = 100;
static bool c_(void){return conn;}
static uint32_t g_(void){return ids++;}
static uint32_t s_(const rpc_datetime_t *d){(void)d;return ids++;}
static const timescreen_io_t io = {c_, g_, s_};
static void dump(const char *n){FILE*f=fopen(n,"wb");fprintf(f,"P6 480 480 255\n");for(int i=0;i<480*480;i++){uint32_t c=pal[fb[i]];fputc(c>>16,f);fputc((c>>8)&255,f);fputc(c&255,f);}fclose(f);}
int main(void){
  uint32_t P[] = {0x0d1014, 0xeceff1, 0x7d8790, 0x1b2128, 0x262d36, 0xff8200, 0xff8200, 0xfe8a2c, 0, 0xe5484d, 0x46a758, 0x3a434e};
  memcpy(pal,P,sizeof P);
  clock_dt_t fd = {2026,11,28,3,51,40}; clock_set(&fd);
  timescreen_open(&io); dump("ts_1_unsynced.ppm");
  // NTP done
  clock_set_utc(1795831938123ll, now_us, 12); st = NTP_DONE; msg = "Synchronisé (4/4 réponses, ±12 ms)";
  now_us += 1000000; timescreen_tick(6000); dump("ts_2_ntp.ppm");
  // measure: simulate Flipper 37.24 s behind... replies
  timescreen_touch(true, 300, 360, 7000); timescreen_touch(false, 300, 360, 7050);
  uint32_t t = 7050; int64_t off = -37240;
  for (int i=0;i<300;i++){ t+=10; now_us += 10000; timescreen_tick(t);
     // answer pending request immediately (30 ms later)
     static uint32_t last=0; if (ids-1!=last && ids>100){ last=ids-1; int64_t lm; now_us+=30000; clock_local_ms_at(now_us,&lm); now_us-=15000; clock_dt_t d; clock_dt_from_s((lm+off-15)/1000,&d); rpc_datetime_t r={d.year,d.month,d.day,d.hour,d.minute,d.second,1}; now_us+=15000; timescreen_on_datetime(&r,last);} }
  dump("ts_3_measured.ppm");
  timescreen_touch(true, 200, 430, t+10); timescreen_touch(false, 200, 430, t+60); timescreen_tick(t+70); dump("ts_4_confirm.ppm");
  return 0;
}
