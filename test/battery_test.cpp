#include "../src/app/battery.h"
#include <stdio.h>
int main(){ int f=0; auto chk=[&](const char*n,long g,long w){ if(g!=w){printf("FAIL %s got %ld want %ld\n",n,g,w);f++;} };
  // divider 100k/47k: 8.4 V -> 2.853 V? (47/147*8.4=2.686)
  chk("divider 8.4V", bat_pack_mv(2686,100000,47000,1000)/10, 840);
  chk("cal +1%", bat_pack_mv(2686,100000,47000,1010)/10, 848);
  chk("pct full", bat_percent(4200),100); chk("pct empty", bat_percent(3200),0); chk("pct 3.85", bat_percent(3850),50);
  BatCfg c; BatMonitor m; uint32_t t=0;
  // 2S, 7.8 V: ok
  for(int i=0;i<30;i++){ m.feed(7800,t,c); t+=200; } chk("ok",m.level,BAT_OK);
  // drop to 6.9 V (3.45/cell) -> LOW, but only after 3 s
  for(int i=0;i<10;i++){ m.feed(6900,t,c); t+=200; } chk("still ok within hold",m.level,BAT_OK);
  for(int i=0;i<40;i++){ m.feed(6900,t,c); t+=200; } chk("low after hold",m.level,BAT_LOW);
  // a short load drop does not alarm: back to 7.8
  BatMonitor m2; t=0; for(int i=0;i<30;i++){ m2.feed(7800,t,c); t+=200; }
  for(int i=0;i<4;i++){ m2.feed(6000,t,c); t+=200; } for(int i=0;i<30;i++){ m2.feed(7800,t,c); t+=200; } chk("spike ignored",m2.level,BAT_OK);
  // critical 6.4 V
  for(int i=0;i<60;i++){ m.feed(6400,t,c); t+=200; } chk("crit",m.level,BAT_CRIT);
  // hysteresis: 6.7 V (3.35/cell) is below critical (3.30)+80 mV -> stays critical
  for(int i=0;i<60;i++){ m.feed(6700,t,c); t+=200; } chk("hysteresis stays crit",m.level,BAT_CRIT);
  for(int i=0;i<60;i++){ m.feed(6850,t,c); t+=200; } chk("up to low",m.level,BAT_LOW);   // 3.425 > 3.38 -> low (still < 3.58)
  for(int i=0;i<60;i++){ m.feed(7500,t,c); t+=200; } chk("back ok",m.level,BAT_OK);
  printf(f?"FAILED\n":"battery core OK\n"); return f; }
