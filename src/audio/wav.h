#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  WAV player core (Arduino-independent, tested on the host).
//  PCM 8/16 bit, mono/stereo, any sample rate → 44.1 kHz stereo int16 output,
//  with linear resampling and software volume. File access is abstracted by
//  ByteSource (an SD file on the ESP, memory on the host).
// ═══════════════════════════════════════════════════════════════════════════════
#include <string.h>
#include "audio_stream.h"

class WavPlayer : public AudioStream {
public:
    // Opens and prepares the playback. false: unsupported / damaged file.
    bool open(ByteSource* src) override {
        _src = src; _ok = false; _eof = false; _bufPos = _bufLen = 0; _frac = 0;
        uint8_t h[12];
        if (!src->seek(0) || src->read(h, 12) != 12) return false;
        if (memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
        size_t pos = 12; bool haveFmt = false; uint32_t dataLen = 0; size_t dataPos = 0; bool haveData = false;
        for (int guard = 0; guard < 32; guard++) {
            uint8_t ch[8];
            if (!src->seek(pos) || src->read(ch, 8) != 8) break;
            uint32_t len = le32(ch + 4);
            if (!memcmp(ch, "fmt ", 4)) {
                uint8_t f[16]; if (len < 16 || src->read(f, 16) != 16) return false;
                uint16_t fmt = le16(f), chn = le16(f + 2), bits = le16(f + 14);
                _rate = le32(f + 4);
                if (fmt != 1 || (chn != 1 && chn != 2) || (bits != 8 && bits != 16) || _rate < 4000 || _rate > 96000) return false;
                _chn = (uint8_t)chn; _bits = (uint8_t)bits; haveFmt = true;
            } else if (!memcmp(ch, "data", 4)) {
                dataPos = pos + 8; dataLen = len; haveData = true; break;
            }
            pos += 8 + len + (len & 1);                       // chunks are aligned to an even address
        }
        if (!haveFmt || !haveData) return false;
        _frameBytes = (size_t)_chn * (_bits / 8);
        _remain = dataLen;                                    // with a length of 0 / a wrong length EOF decides
        if (!src->seek(dataPos)) return false;
        _step = (uint32_t)(((uint64_t)_rate << 16) / WAV_OUT_RATE);
        _ok = true;
        if (!fetch(_l0, _r0)) { _ok = false; return false; }  // empty data
        if (!fetch(_l1, _r1)) { _l1 = _l0; _r1 = _r0; _eof = true; }
        return true;
    }

    // Writes at most `frames` stereo frames (L,R,L,R…). The number returned is < frames
    // if the file has ended; the caller fills the rest with zeros.
    size_t render(int16_t* out, size_t frames, uint8_t volume /*0..30*/) override {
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
                if (!fetch(_l1, _r1)) { _eof = true; }
            }
        }
        return n;
    }
    bool finished() const override { return !_ok || _finished; }
    void close() override { _ok = false; }

private:
    ByteSource* _src = nullptr;
    bool _ok = false, _eof = false, _finished = false;
    uint32_t _rate = 0, _step = 0, _frac = 0, _remain = 0;
    uint8_t _chn = 1, _bits = 16; size_t _frameBytes = 2;
    int16_t _l0 = 0, _r0 = 0, _l1 = 0, _r1 = 0;
    uint8_t _buf[1024]; size_t _bufPos = 0, _bufLen = 0;

    static uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
    static uint32_t le32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

    bool getBytes(uint8_t* dst, size_t n) {                   // buffered read (the SD card is not called byte by byte)
        while (n) {
            if (_bufPos == _bufLen) {
                size_t want = sizeof _buf;
                if (_remain && want > _remain) want = _remain;
                _bufLen = _src->read(_buf, want); _bufPos = 0;
                if (!_bufLen) return false;
                if (_remain) _remain -= (uint32_t)_bufLen;
            }
            size_t k = _bufLen - _bufPos; if (k > n) k = n;
            memcpy(dst, _buf + _bufPos, k); dst += k; _bufPos += k; n -= k;
        }
        return true;
    }
    bool fetch(int16_t& l, int16_t& r) {
        uint8_t f[4];
        if (!getBytes(f, _frameBytes)) return false;
        if (_bits == 16) {
            l = (int16_t)(f[0] | (f[1] << 8));
            r = _chn == 2 ? (int16_t)(f[2] | (f[3] << 8)) : l;
        } else {                                              // 8 bit: unsigned
            l = (int16_t)((f[0] - 128) * 256);
            r = _chn == 2 ? (int16_t)((f[1] - 128) * 256) : l;
        }
        return true;
    }
};
