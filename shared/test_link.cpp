#include "anytx_link.h"
#include <stdio.h>
#include <stdlib.h>
#include <vector>
static int fails = 0;
#define CHECK(c) do{ if(!(c)){ printf("FAIL %s:%d  %s\n",__FILE__,__LINE__,#c); fails++; } }while(0)

// feeds a byte stream, returns all frames found
static std::vector<LinkFrame> feed(LinkParser& p, const std::vector<uint8_t>& s){
    std::vector<LinkFrame> out;
    for(uint8_t b: s){ if(p.push(b)) out.push_back(p.frame()); }
    return out;
}
static std::vector<uint8_t> mk(uint8_t type,uint8_t seq,const void*pl,uint8_t len){
    uint8_t b[ANYTX_LINK_MAX_FRAME]; size_t n=linkEncode(b,type,seq,pl,len);
    return std::vector<uint8_t>(b,b+n);
}
int main(){
    // 1) roundtrip, WireFast
    WireFast f{}; for(int i=0;i<16;i++){f.ch[i]=172+i*100; f.axes[i]=-32768+i*4000;} f.buttons=0xDEADBEEF; f.num_axes=6; f.num_buttons=12;
    { LinkParser p; auto r=feed(p,mk(MSG_FAST,7,&f,sizeof f));
      CHECK(r.size()==1); CHECK(r[0].type==MSG_FAST&&r[0].seq==7&&r[0].len==sizeof f);
      WireFast g; memcpy(&g,r[0].payload,sizeof g); CHECK(!memcmp(&f,&g,sizeof f)); }

    // 2) zero-length payload
    { LinkParser p; auto r=feed(p,mk(MSG_PING,1,nullptr,0)); CHECK(r.size()==1 && r[0].len==0); }

    // 3) max-length payload
    { uint8_t big[255]; for(int i=0;i<255;i++) big[i]=(uint8_t)i; LinkParser p;
      auto r=feed(p,mk(MSG_CFG_DATA,9,big,255)); CHECK(r.size()==1&&r[0].len==255&&!memcmp(big,r[0].payload,255)); }

    // 4) garbage before, between, after + SOF bytes inside payload
    { uint8_t pl[8]={0xA5,0xA5,0x01,0xA5,0x00,0xA5,0xA5,0xA5}; auto a=mk(MSG_EVENT,1,pl,8), b=mk(MSG_EVENT,2,pl,8);
      std::vector<uint8_t> s={0x00,0xA5,0xA5,0x12,0xFF,0xA5}; s.insert(s.end(),a.begin(),a.end());
      s.push_back(0xA5); s.push_back(0x10); s.insert(s.end(),b.begin(),b.end()); s.push_back(0xA5);
      LinkParser p; auto r=feed(p,s); CHECK(r.size()==2); CHECK(r.size()==2&&r[0].seq==1&&r[1].seq==2); }

    // 5) corrupted frame followed by good frame: bad one dropped, good one recovered
    { WireEvent e{EV_TOAST,TOAST_SAVED}; auto bad=mk(MSG_EVENT,1,&e,sizeof e); bad[5]^=0x40; auto good=mk(MSG_EVENT,2,&e,sizeof e);
      std::vector<uint8_t> s=bad; s.insert(s.end(),good.begin(),good.end());
      LinkParser p; auto r=feed(p,s); CHECK(r.size()==1&&r[0].seq==2); CHECK(p.bad()>=1); }

    // 6) truncated frame (len claims more than arrives) must not swallow the NEXT good frame forever
    { WireEvent e{EV_TOAST,1}; auto trunc=mk(MSG_EVENT,1,&e,sizeof e); trunc.resize(trunc.size()-3);
      auto good=mk(MSG_EVENT,2,&e,sizeof e); std::vector<uint8_t> s=trunc; s.insert(s.end(),good.begin(),good.end());
      s.insert(s.end(),20,0x00); // trailing idle/noise lets the rescan complete
      LinkParser p; auto r=feed(p,s); CHECK(r.size()>=1); bool found=false; for(auto&x:r) if(x.seq==2) found=true; CHECK(found); }

    // 7) fuzz: random noise + valid frames at random positions; every valid frame must be found, no crash
    srand(1); int total=0, got=0;
    for(int iter=0; iter<300; iter++){
        std::vector<uint8_t> s; std::vector<uint8_t> seqs;
        int nf = 1+rand()%6;
        for(int k=0;k<nf;k++){
            int noise=rand()%40; for(int i=0;i<noise;i++) s.push_back((uint8_t)(rand()%4? rand():0xA5));
            uint8_t pl[120]; uint8_t len=rand()%120; for(int i=0;i<len;i++) pl[i]=(uint8_t)(rand()%5?rand():0xA5);
            uint8_t sq=(uint8_t)(iter*7+k); auto fr=mk(MSG_FAST,sq,pl,len); s.insert(s.end(),fr.begin(),fr.end()); seqs.push_back(sq);
        }
        s.insert(s.end(),300,0x00);   // flush: lets any half-parsed false frame resolve
        LinkParser p; auto r=feed(p,s); total+=nf;
        size_t j=0; for(auto&x:r){ if(j<seqs.size() && x.seq==seqs[j]) { got++; j++; } }
    }
    printf("fuzz: found %d of %d valid frames\n",got,total);
    CHECK(got==total);

    // 8) wire struct sizes
    printf("sizes: Fast=%zu Slow=%zu Expo=%zu MixLine=%zu Output=%zu Curve=%zu GVar=%zu Control=%zu LibItem=%zu SF=%zu Global=%zu Sound=%zu ElrsParam=%zu\n",
        sizeof(WireFast),sizeof(WireSlow),sizeof(WireExpo),sizeof(WireMixLine),sizeof(WireOutput),sizeof(WireCurve),sizeof(WireGVar),sizeof(WireControl),sizeof(WireLibItem),
        sizeof(WireSF),sizeof(WireGlobal),sizeof(WireSound),sizeof(WireElrsParam));
    CHECK(sizeof(WireExpo)==13 && sizeof(WireMixLine)==17 && sizeof(WireOutput)==16 && sizeof(WireCurve)==41 && sizeof(WireGVar)==14);

    // 9) throughput budget: FAST @50 Hz + SLOW @5 Hz at 921600 baud (10 bits/byte)
    double bps=(50.0*(sizeof(WireFast)+6)+5.0*(sizeof(WireSlow)+6))*10; printf("stream load: %.1f%% of 921600 baud\n",bps/921600*100);

    printf(fails?"\n%d FAILED\n":"\nALL OK\n",fails); return fails!=0;
}
