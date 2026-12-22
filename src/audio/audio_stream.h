#pragma once
// A lejátszható hangformátumok közös felülete: a hanglejátszó taszk csak ezt ismeri.
#include <stdint.h>
#include <stddef.h>

#define WAV_OUT_RATE 44100

struct ByteSource {
    virtual ~ByteSource() {}
    virtual size_t read(uint8_t* dst, size_t n) = 0;     // az olvasott bájtok száma
    virtual bool   seek(size_t pos) = 0;
};

struct AudioStream {
    virtual ~AudioStream() {}
    virtual bool   open(ByteSource* src) = 0;            // false: nem támogatott / sérült fájl
    // Legfeljebb `frames` sztereo képkockát ír ki (L,R,L,R…) 44,1 kHz-en; < frames, ha a fájl véget ért.
    virtual size_t render(int16_t* out, size_t frames, uint8_t volume /*0..30*/) = 0;
    virtual bool   finished() const = 0;
    virtual void   close() = 0;
};
