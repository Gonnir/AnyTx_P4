#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Memórián belüli link a motor (LinkServer) és a kezelőfelület (LinkClient) között
//
//  Az RP2040 + panel felállásban a kettő egy 921600 baudos UART-on beszélt. Itt ugyanazon a chipen
//  futnak, két külön taszkban (motor: core 1, UI: core 0), és a régi protokoll két egyirányú,
//  zárolásmentes gyűrűpufferen (egy író, egy olvasó) megy át. A protokollt megtartottuk:
//    - a motor és a UI így sosem nyúl egymás adataihoz közvetlenül (nincs szálbiztonsági kérdés),
//    - a teljes, tesztelt szinkronizálási logika (HELLO, ACK/NAK, újraküldés, cache) változatlan,
//    - egy külső kezelőfelület (pl. a régi ESP32-S3 panel) elvileg ugyanígy illeszthető maradna.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>
#include <atomic>
#include "anytx_link.h"
#include "../engine/link.h"
#include "../app/link_client.h"

template <size_t N>
struct SpscRing {
    static_assert((N & (N - 1)) == 0, "N must be a power of two");
    uint8_t buf[N];
    std::atomic<size_t> head{0}, tail{0};      // head: író, tail: olvasó
    size_t used() const { return head.load(std::memory_order_acquire) - tail.load(std::memory_order_acquire); }
    size_t space() const { return N - used(); }
    size_t push(const uint8_t* d, size_t n) {
        size_t h = head.load(std::memory_order_relaxed), t = tail.load(std::memory_order_acquire);
        size_t room = N - (h - t); if (n > room) n = room;
        for (size_t i = 0; i < n; i++) buf[(h + i) & (N - 1)] = d[i];
        head.store(h + n, std::memory_order_release);
        return n;
    }
    int pop() {
        size_t t = tail.load(std::memory_order_relaxed);
        if (t == head.load(std::memory_order_acquire)) return -1;
        uint8_t b = buf[t & (N - 1)];
        tail.store(t + 1, std::memory_order_release);
        return b;
    }
};

class LoopbackLink {
public:
    // a motor oldala (LinkServer)
    struct EngineSide : LinkIO {
        LoopbackLink* o;
        int  read() override { return o->_toEng.pop(); }
        int  writable() override { return (int)o->_toUi.space(); }
        void write(const uint8_t* d, size_t n) override {
            // A UI a másik magon üríti; ha (pl. egy hosszú companion-dump alatt) betelne, rövid ideig várunk.
            uint32_t waited = 0;
            while (n) {
                size_t k = o->_toUi.push(d, n); d += k; n -= k;
                if (n) { if (!o->_yield || waited++ > 400) return; o->_yield(); }
            }
        }
    };
    // a UI oldala (LinkClient)
    struct UiSide : LinkTransport {
        LoopbackLink* o;
        size_t   write(const uint8_t* d, size_t n) override { return o->_toEng.push(d, n); }
        int      read() override { return o->_toUi.pop(); }
        uint32_t ms() override { return o->_ms ? o->_ms() : 0; }
    };

    LoopbackLink(uint32_t (*ms)(), void (*yield1ms)()) : _ms(ms), _yield(yield1ms) { eng.o = this; ui.o = this; }
    EngineSide eng;
    UiSide     ui;

private:
    SpscRing<16384> _toEng;
    SpscRing<32768> _toUi;     // a motor küld többet (csatorna-folyam, ELRS-fa, tunnel); teli gyűrűnél a motor kicsit vár
    uint32_t (*_ms)();
    void (*_yield)();
};
