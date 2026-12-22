#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  MP3-dekóder (minimp3, CC0) → 44,1 kHz sztereo int16, lineáris átmintavételezéssel.
//  Folyamatos olvasás: a fájlt nem kell a memóriába tölteni, 16 KiB-os bemeneti puffer elég.
//  Támogatott: MPEG-1/2/2.5 Layer 3 (8-48 kHz), mono/sztereo, CBR/VBR, ID3v2 címke az elején.
//  Egy lejátszóobjektum kb. 30 KiB RAM-ot használ; a dekódolás ~6 KiB vermet igényel.
//  EGY fordítási egységből szabad include-olni (a minimp3 implementációját húzza be).
// ═══════════════════════════════════════════════════════════════════════════════
#define MINIMP3_ONLY_MP3
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
#include <string.h>
#include "audio_stream.h"

class Mp3Player : public AudioStream {
public:
    bool open(ByteSource* src) override {
        _src = src; _ok = false; _eof = false; _finished = false; _frac = 0;
        _inPos = _inLen = 0; _inEnd = false; _pcmN = _pcmPos = 0; _step = 0; _chn = 2;
        mp3dec_init(&_dec);
        size_t pos = 0; uint8_t h[10];
        if (!src->seek(0)) return false;
        if (src->read(h, 10) == 10 && !memcmp(h, "ID3", 3) && !((h[6] | h[7] | h[8] | h[9]) & 0x80)) {
            pos = 10 + (((size_t)h[6] << 21) | ((size_t)h[7] << 14) | ((size_t)h[8] << 7) | h[9]);
            if (h[5] & 0x10) pos += 10;                       // lábléc
        }
        if (!src->seek(pos)) return false;
        if (!nextFrame()) return false;                       // az első érvényes keret megadja a formátumot
        _ok = true;
        if (!fetch(_l0, _r0)) { _ok = false; return false; }
        if (!fetch(_l1, _r1)) { _l1 = _l0; _r1 = _r0; _eof = true; }
        return true;
    }

    size_t render(int16_t* out, size_t frames, uint8_t volume) override {
        if (!_ok) return 0;
        uint32_t gain = (uint32_t)volume * volume * 256 / (30 * 30);
        size_t n = 0;
        while (n < frames) {
            if (_finished) break;
            int32_t l = _l0 + (((int32_t)(_l1 - _l0) * (int32_t)_frac) >> 16);
            int32_t r = _r0 + (((int32_t)(_r1 - _r0) * (int32_t)_frac) >> 16);
            out[2 * n]     = (int16_t)((l * (int32_t)gain) >> 8);
            out[2 * n + 1] = (int16_t)((r * (int32_t)gain) >> 8);
            n++;
            _frac += _step;
            while (_frac >= 65536) {
                _frac -= 65536; _l0 = _l1; _r0 = _r1;
                if (_eof) { _finished = true; break; }
                if (!fetch(_l1, _r1)) _eof = true;
            }
        }
        return n;
    }
    bool finished() const override { return !_ok || _finished; }
    void close() override { _ok = false; }

private:
    enum { IN_CAP = 16 * 1024, REFILL_BELOW = 8 * 1024 };
    ByteSource* _src = nullptr;
    mp3dec_t _dec;
    uint8_t  _in[IN_CAP]; size_t _inPos = 0, _inLen = 0; bool _inEnd = false;
    int16_t  _pcm[MINIMP3_MAX_SAMPLES_PER_FRAME]; int _pcmN = 0, _pcmPos = 0; uint8_t _chn = 2;
    bool _ok = false, _eof = false, _finished = false;
    uint32_t _step = 0, _frac = 0;
    int16_t _l0 = 0, _r0 = 0, _l1 = 0, _r1 = 0;

    void refill() {
        if (_inEnd || _inLen - _inPos >= REFILL_BELOW) return;
        if (_inPos) { memmove(_in, _in + _inPos, _inLen - _inPos); _inLen -= _inPos; _inPos = 0; }
        while (_inLen < IN_CAP && !_inEnd) {
            size_t k = _src->read(_in + _inLen, IN_CAP - _inLen);
            if (!k) _inEnd = true; else _inLen += k;
        }
    }
    // Dekódolja a következő keretet a _pcm-be. false: vége a fájlnak (vagy nincs több érvényes keret).
    bool nextFrame() {
        for (int guard = 0; guard < 4096; guard++) {          // a sérült részek átugrása korlátos
            refill();
            mp3dec_frame_info_t info;
            int n = mp3dec_decode_frame(&_dec, _in + _inPos, (int)(_inLen - _inPos), _pcm, &info);
            if (info.frame_bytes <= 0) {                      // nincs elég adat egy kerethez: vége
                if (_inEnd) return false;
                _inPos = _inLen;                              // nem érhető el keret: eldobjuk a puffert és újratöltünk
                continue;
            }
            _inPos += (size_t)info.frame_bytes;
            if (n > 0 && info.hz >= 8000 && (info.channels == 1 || info.channels == 2)) {
                _pcmN = n; _pcmPos = 0; _chn = (uint8_t)info.channels;
                _step = (uint32_t)(((uint64_t)info.hz << 16) / WAV_OUT_RATE);
                return true;
            }
        }
        return false;
    }
    bool fetch(int16_t& l, int16_t& r) {
        if (_pcmPos >= _pcmN && !nextFrame()) return false;
        const int16_t* p = _pcm + (size_t)_pcmPos * _chn;
        l = p[0]; r = _chn == 2 ? p[1] : p[0];
        _pcmPos++;
        return true;
    }
};
