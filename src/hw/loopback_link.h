#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  In-memory link between the engine (LinkServer) and the user interface (LinkClient)
//
//  In the RP2040 + panel setup the two talked over a 921600 baud UART. Here they run on the same
//  chip, in two separate tasks (engine: core 1, UI: core 0), and the old protocol goes over two one-way,
//  lock-free ring buffers (one writer, one reader). The protocol was kept:
//    - this way the engine and the UI never touch each other's data directly (no thread safety questions),
//    - the whole, tested synchronisation logic (HELLO, ACK/NAK, retransmission, cache) is unchanged,
//    - an external user interface (e.g. the old ESP32-S3 panel) could in principle still be attached the same way.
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
    std::atomic<size_t> head{0}, tail{0};      // head: writer, tail: reader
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
    // the engine's side (LinkServer)
    struct EngineSide : LinkIO {
        LoopbackLink* o;
        int  read() override { return o->_toEng.pop(); }
        int  writable() override { return (int)o->_toUi.space(); }
        void write(const uint8_t* d, size_t n) override {
            // The UI drains it on the other core; if it filled up (e.g. during a long companion dump), we wait briefly.
            uint32_t waited = 0;
            while (n) {
                size_t k = o->_toUi.push(d, n); d += k; n -= k;
                if (n) { if (!o->_yield || waited++ > 400) return; o->_yield(); }
            }
        }
    };
    // the UI's side (LinkClient)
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
    SpscRing<32768> _toUi;     // the engine sends more (channel stream, ELRS tree, tunnel); with a full ring the engine waits a little
    uint32_t (*_ms)();
    void (*_yield)();
};
