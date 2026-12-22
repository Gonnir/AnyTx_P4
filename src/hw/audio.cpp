#include "log.h"
#include <Arduino.h>
#include <FS.h>
#include "board.h"
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "board_pins.h"
#include "../audio/wav.h"
#include "../audio/mp3.h"
#include "../audio/tone.h"
#include <new>
#include <esp_heap_caps.h>
#include "audio.h"

namespace {
enum CmdType : uint8_t { C_PLAY, C_QUEUE, C_STOP, C_BEEP };   // C_PLAY megszakít, C_QUEUE sorba áll (mint a DFPlayer-sor az RP-n); C_BEEP: csipogás (track = fajta << 8 | érték)
struct Cmd { CmdType t; uint16_t track; };

struct SdSource : ByteSource {
    File f;
    size_t read(uint8_t* dst, size_t n) override { return f ? f.read(dst, n) : 0; }
    bool   seek(size_t pos) override { return f && f.seek(pos); }
};

const SoundIndex* g_idx = nullptr;
char              g_dir[48] = "/";
QueueHandle_t     g_q = nullptr;
volatile uint8_t  g_vol = 20;
volatile bool     g_busy = false;
volatile uint8_t  g_beepLevel = 60;              // a csipogás hangereje a fő hangerőhöz képest, %; 0 = néma
volatile bool     g_beepFallback = true;         // hiányzó hangfájl / SD helyett riasztó csipogás
i2s_chan_handle_t g_tx = nullptr;

constexpr size_t FR = 256;                         // egy menet: 256 sztereo képkocka

void task(void*) {
    static int16_t buf[FR * 2];
    static SdSource src; static WavPlayer wav;          // statikus: nagy puffereik nem a veremre kerülnek
    // az MP3-dekóder (~27 KB) a PSRAM-ban: a belső RAM a Wi-Fi (ESP-Hosted) foglalásainak kell
    static Mp3Player& mp3 = *new (heap_caps_malloc(sizeof(Mp3Player), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) Mp3Player;
    static ToneGen tone;                               // hanggenerátor: a fájl fölé keverve (src/audio/tone.h)
    AudioStream* dec = nullptr; bool playing = false;
    uint16_t pend[12]; uint8_t pn = 0;                  // várakozó sávok: a perc-bemondás "szám + percek" párja ide kerül
    auto start = [&](uint16_t track) -> bool {
        const char* name = g_idx ? g_idx->find(track) : nullptr;
        if (!name) {
            Log.printf("audio: no file for track %u\n", track);
            if (g_beepFallback && g_beepLevel) tone.pattern(BEEP_ALERT, 0);   // SD / hangcsomag nélkül is hallatszik a riasztás
            return false;
        }
        char path[64]; snprintf(path, sizeof path, "%s%s%s", g_dir, g_dir[1] ? "/" : "", name);
        src.f = board_sd_fs().open(path, FILE_READ);
        dec = SoundIndex::isMp3(name) ? static_cast<AudioStream*>(&mp3) : static_cast<AudioStream*>(&wav);
        if (!src.f || !dec->open(&src)) {
            Log.printf("audio: cannot play %s\n", path); src.f.close();
            if (g_beepFallback && g_beepLevel) tone.pattern(BEEP_ALERT, 0);
            return false;
        }
        playing = true; g_busy = true; return true;
    };
    auto stop = [&]() { if (playing) { dec->close(); src.f.close(); playing = false; g_busy = false; } };
    auto next = [&]() { while (!playing && pn) { uint16_t t = pend[0]; memmove(pend, pend + 1, --pn * sizeof pend[0]); start(t); } };
    for (;;) {
        Cmd c;
        TickType_t wait = (playing || tone.active()) ? 0 : portMAX_DELAY;
        while (xQueueReceive(g_q, &c, wait) == pdTRUE) {
            wait = 0;
            if (c.t == C_BEEP) { if (g_beepLevel) tone.pattern((uint8_t)(c.track >> 8), (uint8_t)c.track); continue; }   // a fájlt nem állítja le
            if (c.t == C_QUEUE) {                       // sorba: csak ha éppen szól valami, különben indul
                if (playing) { if (pn < 12) pend[pn++] = c.track; }
                else start(c.track);
                continue;
            }
            stop(); pn = 0;                             // C_PLAY / C_STOP: előzőt és a sort is eldobja
            if (c.t == C_PLAY) start(c.track);
        }
        if (!playing && !tone.active()) continue;
        size_t n = playing ? dec->render(buf, FR, g_vol) : 0;
        if (n < FR) memset(buf + 2 * n, 0, (FR - n) * 4);
        tone.mix(buf, FR, ToneGen::amplitude(g_vol, g_beepLevel));   // a csipogás a hang fölé (telítéssel)
        size_t wr = 0;
        i2s_channel_write(g_tx, buf, FR * 4, &wr, portMAX_DELAY);   // a DMA üteme szabályozza a sebességet
        if (playing && dec->finished()) { stop(); next(); }
    }
}
} // namespace

void audio_begin(const SoundIndex* idx, const char* dir) {
    board_amp_mute();                                // az erősítő csak a kodek után kapcsol be (nincs pattanás)

    g_idx = idx; snprintf(g_dir, sizeof g_dir, "%s", dir);
    g_q = xQueueCreate(16, sizeof(Cmd));   // egy felolvasott érték akár 6-7 sáv

    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = 6; cc.dma_frame_num = FR; cc.auto_clear = true;   // üresjáratban a DMA nullákat ad: csend, nincs zaj
    if (i2s_new_channel(&cc, &g_tx, nullptr) != ESP_OK) { Log.println("audio: i2s_new_channel failed"); return; }
    i2s_std_config_t sc = {};
    sc.clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(WAV_OUT_RATE);
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    sc.gpio_cfg.mclk = (gpio_num_t)PIN_I2S_MCLK; sc.gpio_cfg.bclk = (gpio_num_t)PIN_I2S_BCLK; sc.gpio_cfg.ws = (gpio_num_t)PIN_I2S_LRCK;
    sc.gpio_cfg.dout = (gpio_num_t)PIN_I2S_DOUT; sc.gpio_cfg.din = I2S_GPIO_UNUSED;
    if (i2s_channel_init_std_mode(g_tx, &sc) != ESP_OK || i2s_channel_enable(g_tx) != ESP_OK) { Log.println("audio: i2s init failed"); return; }
    delay(5);                                        // az MCLK már fut: a kodek most inicializálható
    board_codec_begin();
    // a verem a PSRAM-ban (16 KB belső RAM-ot spórol a Wi-Fi-nek): ez a taszk csak az SD-ről olvas és I2S-re ír,
    // a belső flash-t (amíg az írás alatt a gyorsítótár tiltva van) nem használja
    if (xTaskCreatePinnedToCoreWithCaps(task, "audio", 16384, nullptr, 3, nullptr, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS)
        xTaskCreatePinnedToCore(task, "audio", 16384, nullptr, 3, nullptr, 0);
}
void audio_play(uint16_t track) { if (g_q) { Cmd c{ C_PLAY, track }; xQueueSend(g_q, &c, 0); } }
void audio_enqueue(uint16_t track) { if (g_q) { Cmd c{ C_QUEUE, track }; xQueueSend(g_q, &c, 0); } }
void audio_stop()               { if (g_q) { Cmd c{ C_STOP, 0 };     xQueueSend(g_q, &c, 0); } }
void audio_beep(uint8_t kind, uint8_t param) { if (g_q) { Cmd c{ C_BEEP, (uint16_t)((kind << 8) | param) }; xQueueSend(g_q, &c, 0); } }
void audio_set_beep(uint8_t level_pct, bool fallback) { g_beepLevel = level_pct > 100 ? 100 : level_pct; g_beepFallback = fallback; }
void audio_set_volume(uint8_t v){ g_vol = v > 30 ? 30 : v; }
bool audio_busy()               { return g_busy; }
