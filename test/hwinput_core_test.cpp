#include "../src/hw/hwinput_core.h"
#include <stdio.h>
#include <stdlib.h>
// gray code order: 00 -> 01 -> 11 -> 10 (A bit0, B bit1) : A changes first = one direction
static int run(QuadDecoder& q, const int* seq, int n){ int sum=0; for(int i=0;i<n;i++) sum+=q.step(seq[i]&1,(seq[i]>>1)&1); return sum; }
int main(){
  int fails=0;
  auto chk=[&](const char*n,int got,int want){ if(got!=want){printf("FAIL %s got %d want %d\n",n,got,want);fails++;} };
  int cw[]={1,3,2,0}, ccw[]={2,3,1,0};
  QuadDecoder q; q.step(0,0);   // priming
  int s=0; for(int k=0;k<5;k++){ int seq[4]; for(int i=0;i<4;i++) seq[i]=cw[i]; s+=run(q,seq,4);} chk("5 detents cw",s,5);
  s=0; for(int k=0;k<3;k++) s+=run(q,ccw,4); chk("3 detents ccw",s,-3);
  // bouncing: 00->01->00->01->00->01->11->10->00  (noise at the start) = 1 detent
  int bounce[]={1,0,1,0,1,3,2,0}; chk("bounce",run(q,bounce,8),1);
  // turning back within a detent: half a detent forward, back -> 0
  int half[]={1,3,1,0}; chk("partial back",run(q,half,4),0);
  // a skipped state (00->11) does not count, normal afterwards
  int skip[]={3,2,0}; (void)skip; QuadDecoder q2; q2.step(0,0); int sk[]={3}; chk("skip invalid",run(q2,sk,1),0);
  // half step (2/detent)
  QuadDecoder h; h.stepsPerDetent=2; h.step(0,0); s=0; for(int k=0;k<4;k++) s+=run(h,cw,4); chk("half-step 4 turns = 8 detents",s,8);
  // button filter
  BtnFilter f; int ch=0; uint32_t t=0; for(int i=0;i<5;i++){ ch+=f.update(i%2,t); t+=3;} chk("button bounce ignored",ch,0);
  for(int i=0;i<10;i++){ ch+=f.update(true,t); t+=5; } chk("button press",ch,1); chk("state",f.state,1);
  for(int i=0;i<10;i++){ ch+=f.update(false,t); t+=5; } chk("button release",ch,2);
  printf(fails?"FAILED\n":"core OK\n"); return fails;
}
