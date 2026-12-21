// SPDX-License-Identifier: Apache-2.0
#include "yomi.h"
#include "compute.h"
#include <M5Unified.h>
#include "StopwatchAudioHardware.h"
#include "round.h"
#include "watch_panel.h"
#define BOARD_LABEL "StopWatch"
#include <esp_heap_caps.h>
#include <esp_spi_flash.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <cstring>
#include <cstdlib>

extern "C" const int8_t s3_tts[];
extern "C" const uint8_t s3_stage[];
namespace {
using namespace stage;
using roundui::Action;
View ui;
Editor editor;
uint16_t *screen, *face;
const char *initError = "unknown";
bool editing = false, initialized = false;
enum VoiceMode { DistillMode, FastMode, FullMode, ModeCount };
constexpr const char *modes[] = {"DISTILL", "FAST", "FULL"};
static_assert(sizeof(modes) / sizeof(*modes) == ModeCount);
const char *lines[] = {"こんにちは、あいろぐだよ。", "おはよう！", "今日はいい天気ですね。"};
int mode = CHIBI_DISTILL ? DistillMode : FullMode;

uint32_t idleAt, drawAt, repeatAt;
Action held = Action::None;
constexpr int PCMBytes = 2 * chibi::MaxFrames * chibi::Hop;
struct Clip {
    char input[210];
    int speed;
    chibi::yomi::Reading reading;
    chibi::Result audio;
    int16_t *pcm;
    int64_t begin, end;
};
Clip clips[2], *last;
QueueHandle_t requests, done;
void producer(void *) {
    Clip *c = nullptr;
    for (;;) {
        xQueueReceive(requests, &c, portMAX_DELAY);
        c->begin = esp_timer_get_time();
        bool ok = chibi::yomi::read(c->input, c->reading, c->speed == DistillMode);
        c->audio = ok ? chibi::speak(c->reading.phones, c->speed != FullMode, c->speed == DistillMode)
                      : chibi::Result{};
        c->audio.elapsed += c->reading.us;
        // The next inference owns the workspace, never the playing PCM.
        if (c->audio.samples)
            memcpy(c->pcm, c->audio.pcm, c->audio.samples * 2);
        c->audio.pcm = c->pcm;
        c->end = esp_timer_get_time();
        xQueueSend(done, &c, portMAX_DELAY);
    }
}
void submit(int slot, const char *input) {
    auto *job = &clips[slot];
    job->speed = mode;
    snprintf(job->input, sizeof job->input, "%s", input);
    xQueueSend(requests, &job, portMAX_DELAY);
}

void controls() {
    if (editing)
        roundui::keyboard(screen, editor);
    else {
        roundui::home(screen, ui);
        roundui::avatar(screen, face, ui);
    }
    watchPanel::present(screen);
}
void animate(int age, int length = 0, unsigned mouth = 0, bool panel = false) {
    portrait(face, 0, ui.phase, ui.selected, age, length, mouth);
    if (panel)
        roundui::home(screen, ui);
    roundui::avatar(screen, face, ui);
    watchPanel::present(screen);
    drawAt = millis();
}
void setVolume(int v) {
    ui.volume = v;
    M5.Speaker.setVolume(rawVolume(v));
}
void volume(int v) {
    setVolume(v);
    controls();
}
Action touch() {
    M5.update();
    if (M5.BtnA.wasPressed())
        return Action::Minus;
    if (M5.BtnB.wasPressed())
        return Action::Plus;
    auto t = M5.Touch.getDetail();
    if (!t.isPressed()) {
        held = Action::None;
        return Action::None;
    }
    auto a = roundui::hit(t.x, t.y);
    if (t.wasPressed()) {
        held = a;
        repeatAt = millis() + 450;
        return a;
    }
    if (a == held && (a == Action::Minus || a == Action::Plus) && int32_t(millis() - repeatAt) >= 0) {
        repeatAt = millis() + 140;
        return a;
    }
    return Action::None;
}
bool level(Action a) {
    if (a != Action::Minus && a != Action::Plus)
        return false;
    int v = stepVolume(ui.volume, a == Action::Minus ? Quieter : Louder);
    if (ui.volume != v)
        volume(v);
    return true;
}
void selectMode(int i) {
    mode = i;
    ui.distilled = i == DistillMode;
    ui.fast = i != FullMode;
    ui.phase = Idle;
    ui.selected = -1;
    ui.continuous = false;
    ui.samples = 0;
    ui.elapsed = 0;
    idleAt = millis();
    animate(0, 0, 0, true);
}
void report() {
    const auto &a = last ? last->audio : chibi::Result{};
    int64_t read = last ? last->reading.us : 0;
    if (last)
        Serial.printf("YOMI %s %s\n", last->reading.tokens, last->reading.phones);
    static const DRAM_ATTR char timing[] = "PROFILE matrix=%lld attention=%lld\n";
    Serial.printf(timing, a.matrix, a.attention);
    static const DRAM_ATTR char stats[] =
        "TTS samples=%d us=%lld RTF=%.4f encoder=%lld prosody=%lld acoustic=%lld vocoder=%lld "
        "yomi=%lld synth=%lld min_ram=%u min_psram=%u\n";
    Serial.printf(stats, a.samples, a.elapsed, a.rtf(), a.encoder, a.prosody, a.acoustic, a.vocoder, read,
                  a.elapsed - read, unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
                  unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM)));
}
void run(int selected, bool play, bool all = false, const char *custom = nullptr) {
    last = nullptr;
    ui.samples = 0;
    ui.elapsed = 0;
    ui.selected = selected;
    ui.phase = Thinking;
    ui.continuous = all;
    ui.preparing = false;
    int count = all ? 3 : 1, completed = 0, changes = 0, frames = 0, parallel = 0;
    int64_t overlap = 0;
    bool cancel = false, failed = false, pending = true;
    Clip *ready = nullptr;
    animate(0, 0, 0, true);
    submit(0, custom ? custom : lines[selected]);
    for (int i = 0; i < count && !cancel; i++) {
        ui.selected = all ? i : selected;
        if (pending) {
            ui.phase = Thinking;
            ui.preparing = false;
            auto since = millis();
            while (xQueueReceive(done, &ready, pdMS_TO_TICKS(12)) != pdTRUE) {
                auto a = touch();
                level(a);
                if (a == Action::All)
                    cancel = true;
                if (millis() - drawAt >= 84)
                    animate(millis() - since);
            }
            pending = false;
        }
        if (cancel)
            break;
        last = ready;
        ready = nullptr;
        const auto &a = last->audio;
        if (!a.samples) {
            failed = true;
            Serial.println("ERROR input");
            break;
        }
        ++completed;
        ui.samples += a.samples;
        ui.elapsed += a.elapsed;
        report();
        if (!play)
            break;
        ui.phase = Speaking;
        ui.preparing = i + 1 < count;
        animate(0, a.samples / 24, 0, true);
        if (!M5.Speaker.playRaw(a.pcm, a.samples, chibi::Rate, false, 1, 0)) {
            failed = true;
            Serial.println("ERROR speaker");
            break;
        }
        auto start = esp_timer_get_time();
        if (ui.preparing) {
            submit((i + 1) % 2, lines[i + 1]);
            pending = true;
        }

        unsigned previous = 0;
        int duration = a.samples / 24;
        while (M5.Speaker.isPlaying(0) || esp_timer_get_time() - start < duration * 1000LL) {
            int ms = int((esp_timer_get_time() - start) / 1000);
            auto event = touch();
            level(event);
            if (event == Action::All) {
                M5.Speaker.stop(0);
                cancel = true;
                break;
            }

            if (pending && xQueueReceive(done, &ready, 0) == pdTRUE) {
                pending = false;
                ui.preparing = false;
            }
            if (millis() - drawAt >= (pending ? 70 : 42)) {
                unsigned mouth = lips(a, ms);
                changes += mouth != previous;
                previous = mouth;
                animate(ms, duration, mouth);
                ++frames;
                parallel += pending;
            }
            delay(4);
        }

        auto stop = esp_timer_get_time();
        if (ready)
            overlap += std::max<int64_t>(0, std::min(stop, ready->end) - std::max(start, ready->begin));
        else if (pending)
            overlap += stop - start;
    }
    if (pending)
        xQueueReceive(done, &ready, portMAX_DELAY);
    while (M5.Speaker.isPlaying(0))
        delay(2);
    ui.phase = failed ? Error : cancel || !play ? Idle : Finished;
    ui.preparing = false;
    if (cancel)
        ui.selected = -1;
    idleAt = millis();
    animate(0, 0, 0, true);
    Serial.printf("STAGE who=0 count=%d speaking=%d changes=%d parallel=%d overlap_us=%lld samples=%d "
                  "us=%lld cancelled=%d\n",
                  completed, frames, changes, parallel, overlap, ui.samples, ui.elapsed, int(cancel));
    Serial.println("DONE");
}
void command(const char *p) {
    if (!strcmp(p, "?")) {
        Serial.printf("CHIBI 2 " BOARD_LABEL " %s 1.1-dev " CHIBI_VOICE "\n", modes[mode]);
        report();
        return;
    }
    if (editing) {
        Serial.println("ERROR keyboard");
        return;
    }
    const bool alias = !strcmp(p, "蒸留");
    for (int i = CHIBI_DISTILL ? 0 : 1; i < ModeCount; i++)
        if (!strcmp(p, modes[i]) || (i == DistillMode && alias)) {
            selectMode(i);
            Serial.println(p);
            return;
        }
    if (!strcmp(p, "ALL")) {
        run(0, true, true);
        return;
    }
    if (!strcmp(p, "VOL") || !strncmp(p, "VOL ", 4)) {
        if (p[3]) {
            char *end;
            long v = strtol(p + 4, &end, 10);
            if (end == p + 4 || *end || v < 0 || v > 100) {
                Serial.println("ERROR volume");
                return;
            }
            setVolume(v);
        }
        // HWCDC may still be resuming after an idle USB frame. Wait only
        // on this request, and never keep the UI blocked on disconnection.
        for (int ms = 0; ms < 30 && !Serial; ++ms)
            delay(1);
        // Drain the reply before starting the SPI redraw.
        Serial.printf("VOL %d raw=%u\n", ui.volume, M5.Speaker.getVolume());
        Serial.flush();
        if (p[3])
            controls();
        return;
    }
    if (!strcmp(p, "PCM") && last && last->audio.samples) {
        const auto *b = reinterpret_cast<const uint8_t *>(last->pcm);
        Serial.printf("PCM %d\n", last->audio.samples);
        for (int i = 0; i < 2 * last->audio.samples; i += 128) {
            char row[257];
            const char *hex = "0123456789abcdef";
            for (int k = 0; k < 128; k++) {
                row[2 * k] = hex[b[i + k] >> 4];
                row[2 * k + 1] = hex[b[i + k] & 15];
            }
            row[256] = 0;
            Serial.println(row);
            delay(1);
        }
        Serial.println("END");
        return;
    }
    if ((*p == 'P' || *p == 'B') && p[1] >= '0' && p[1] <= '2' && !p[2]) {
        run(p[1] - '0', *p == 'P');
        return;
    }
    if ((*p == 'J' || *p == 'Y') && p[1] == ' ' && p[2]) {
        run(-1, *p == 'J', false, p + 2);
        return;
    }
    Serial.println("ERROR command");
}
void serialInput() {
    static char input[210];
    static unsigned n;
    static bool overflow;
    while (Serial.available()) {
        int c = Serial.read();
        if (c < 0)
            break;
        if (c == '\n' || c == '\r') {
            input[n] = 0;
            if (overflow)
                Serial.println("ERROR length");
            else if (n)
                command(input);
            n = 0;
            overflow = false;
        } else if (!c || n == sizeof(input) - 1)
            overflow = true;
        else
            input[n++] = char(c);
    }
}
// Exercise the target-only SIMD path before enabling any speech commands.
bool checkSimd() {
    alignas(16) int8_t x[192], y[192];
    int reference = 0;
    for (int i = 0; i < 192; ++i) {
        x[i] = (71 * i % 253) - 126;
        y[i] = (17 * i % 251) - 125;
        reference += x[i] * y[i];
    }
    alignas(16) int8_t z[192];
    chibi::copyAligned(z, x, sizeof z);
    int odd = 0;
    for (int i = 0; i < 48; ++i)
        odd += x[i] * y[i];
    return !memcmp(x, z, sizeof z) && chibi::dot<48>(z, y) == odd && chibi::dot<192>(x, y) == reference &&
           chibi::nearest(-1.75f) == -2;
}
const char *start() {
    if (!psramFound())
        return "PSRAM";
    if (M5.Display.width() != roundui::side || M5.Display.height() != roundui::side)
        return "Display";
    if (!checkSimd())
        return "S3 SIMD";
    if (!chibi::init(s3_tts))
        return "TTS workspace";
    // Map two disjoint flash ranges as one view, skipping the 64 KiB
    // page containing the factory data and its backup.
    constexpr size_t yomiBytes = 10084528;
    constexpr size_t pagesNeeded = (yomiBytes + 65535) / 65536;
    int pages[pagesNeeded];
    for (unsigned i = 0; i < pagesNeeded; ++i)
        pages[i] = 0x60 + i + (i >= 0x1e);
    static spi_flash_mmap_handle_t mapping;
    const void *data = nullptr;
    if (spi_flash_mmap_pages(pages, pagesNeeded, SPI_FLASH_MMAP_DATA, &data, &mapping) != ESP_OK)
        return "Yomi map";
    if (!chibi::yomi::initMapped(static_cast<const int8_t *>(data), yomiBytes))
        return "Yomi layout";
    if (!stage::init(s3_stage))
        return "Keshin2D";
    screen = (uint16_t *)ps_malloc(roundui::count * sizeof(uint16_t));
    face = (uint16_t *)ps_malloc(width * height * 2);
    for (auto &c : clips) {
        c.pcm = (int16_t *)ps_malloc(PCMBytes);
        if (!c.pcm)
            return "PCM buffers";
    }
    requests = xQueueCreate(1, sizeof(Clip *));
    done = xQueueCreate(1, sizeof(Clip *));
    if (!screen || !face || !requests || !done)
        return "UI buffers";
    M5.Speaker.setVolume(rawVolume(ui.volume));
    if (!M5.Speaker.begin())
        return "Speaker";
    if (!setStopwatchSpeakerHardware(true))
        return "Audio power";
    if (xTaskCreatePinnedToCore(producer, "chibi", 24576, nullptr, 2, nullptr, 0) != pdPASS)
        return "Producer task";
    return nullptr;
}
} // namespace
void setup() {
    Serial.setRxBufferSize(1024);
    Serial.setTxBufferSize(4096);
    Serial.begin(115200);
    auto cfg = M5.config();
    cfg.internal_mic = false;
    cfg.internal_imu = false;
    cfg.internal_spk = true;
    M5.begin(cfg);
    M5.Display.setRotation(0);
    M5.Mic.end();
    M5.Display.setSwapBytes(true);
    M5.Display.fillScreen(0x101a30u);
    M5.Display.setTextColor(0x79f2d2u);
    M5.Display.setTextDatum(middle_center);
    watchPanel::begin();
    M5.Display.setTextSize(2);
    Serial.printf("BOARD %s %dx%d flash=%u psram=%u\n", BOARD_LABEL, M5.Display.width(), M5.Display.height(),
                  ESP.getFlashChipSize(), ESP.getPsramSize());
    if (auto error = start()) {
        initError = error;
        Serial.printf("ERROR init %s free_psram=%u free_ram=%u\n", error, ESP.getFreePsram(),
                      ESP.getFreeHeap());
        M5.Display.setAutoDisplay(true);
        M5.Display.drawString(error, M5.Display.width() / 2, M5.Display.height() / 2);
        return;
    }
    initialized = true;
    selectMode(mode);
    Serial.printf("CHIBI 2 " BOARD_LABEL " %s 1.1-dev " CHIBI_VOICE " free_psram=%u free_ram=%u\n",
                  modes[mode], ESP.getFreePsram(), ESP.getFreeHeap());
}
void loop() {
    if (!initialized) {
        if (Serial.available()) {
            Serial.read();
            Serial.printf("ERROR init %s %dx%d free=%u\n", initError, M5.Display.width(), M5.Display.height(),
                          ESP.getFreePsram());
        }
        delay(250);
        return;
    }
    serialInput();
    auto a = touch();
    if (editing) {
        auto t = M5.Touch.getDetail();
        if (t.wasPressed()) {
            int action = roundui::key(editor, t.x, t.y);
            if (action)
                editing = false;
            if (action > 0) {
                char buf[128];
                editor.utf8(buf);
                run(-1, true, false, buf);
            } else
                controls();
        }
    } else {
        if (a == Action::Mode) {
            selectMode(mode == FullMode && !CHIBI_DISTILL ? FastMode : (mode + 1) % ModeCount);
        } else if (a == Action::Edit) {
            editing = true;
            controls();
        } else if (a == Action::All)
            run(0, true, true);
        else if (a >= Action::Greet)
            run(int(a) - int(Action::Greet), true);
        else
            level(a);
        if (!editing && millis() - drawAt >= 65)
            animate((millis() - idleAt) % 3600000);
    }
    delay(6);
}
