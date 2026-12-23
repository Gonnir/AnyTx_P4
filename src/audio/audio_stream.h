#pragma once
// Common interface of the playable audio formats: the audio player task knows only this.
#include <stdint.h>
#include <stddef.h>

#define WAV_OUT_RATE 44100

struct ByteSource {
    virtual ~ByteSource() {}
    virtual size_t read(uint8_t* dst, size_t n) = 0;     // number of bytes read
    virtual bool   seek(size_t pos) = 0;
};

struct AudioStream {
    virtual ~AudioStream() {}
    virtual bool   open(ByteSource* src) = 0;            // false: unsupported / damaged file
    // Writes at most `frames` stereo frames (L,R,L,R…) at 44.1 kHz; < frames if the file has ended.
    virtual size_t render(int16_t* out, size_t frames, uint8_t volume /*0..30*/) = 0;
    virtual bool   finished() const = 0;
    virtual void   close() = 0;
};
