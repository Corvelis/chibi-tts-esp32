// SPDX-License-Identifier: Apache-2.0
#include "stage.h"
#include "yomi.h"
#include "yomi_parts.h"
#include <esp_partition.h>
#include "DisplayBlit.h"
#include <M5Unified.h>
#include <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>
#include <driver/usb_serial_jtag.h>
#include <driver/usb_serial_jtag_vfs.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <cstring>
#include <cstdio>

extern "C" const uint8_t chibi_weights[], stage_assets[];
namespace {
using namespace stage;
auto &lcd = M5.Display;
View view;
uint16_t *screen, *face, *cache;
uint32_t *panelBuffer;
constexpr int pixels = width * height;
constexpr int64_t ms = 1000;
int64_t idleSince, lastDraw;
int64_t now() { return esp_timer_get_time(); }
void *external(size_t size) { return heap_caps_aligned_alloc(128, size, MALLOC_CAP_SPIRAM); }
void flush(keshin2d::Rect rect) {
    p4display::rotateInto(panelBuffer, reinterpret_cast<uint32_t *>(screen), nullptr, rect);
    lcd.display(rect.x, rect.y, rect.w, rect.h);
}
void controls() {
    panel(screen, view);
    flush({width, 0, 480 - width, height});
    flush({0, height, 480, 480 - height});
}
constexpr int bankSize = poses + 2 * steps;
uint16_t *pose(int who, int i) { return cache + (who * bankSize + i) * pixels; }
int lineDuration(int line) { return line == 1 ? 1066 : 2293; }
void draw(int age, int duration = 0, unsigned mouth = 0) {
    // The CoreP4X panel is mounted upside-down. Write just the portrait
    // straight into the panel, without copying through the UI canvas.
    uint16_t *dst = reinterpret_cast<uint16_t *>(panelBuffer) + (480 - height) * 480 + (480 - width);
    const bool talking = view.phase == Speaking && view.preparing && age < steps * stepMs &&
                         (view.selected == 0 || view.selected == 1) &&
                         duration == lineDuration(view.selected);
    if (view.phase == Thinking || talking) {
        const int index = talking ? poses + view.selected * steps + age / stepMs : age / 50 % poses;
        const auto *src = pose(view.who, index);
        for (int y = 0; y < height; y++)
            memcpy(dst + y * 480, src + y * width, width * 2);
    }
    if (view.phase != Thinking && (!talking || mouth)) {
        // During overlap the cached rig carries the moving head. Rasterize
        // the real-time vowel over it with the exact same pose and clip.
        auto r = portrait(face, view.who, view.phase, view.selected, talking ? age / stepMs * stepMs : age,
                          duration, mouth, talking);
        for (int y = r.y; y < r.y + r.h; y++) {
            auto *line = reinterpret_cast<uint32_t *>(dst + (height - 1 - y) * 480 + width - r.x - r.w);
            auto *end = reinterpret_cast<const uint32_t *>(face + y * width + r.x + r.w);
            for (int x = 0; x < r.w / 2; x++) {
                uint32_t pair = *--end;
                line[x] = (pair >> 16) | (pair << 16);
            }
        }
    }
    lcd.display(0, 0, width, height);
    lastDraw = now();
}

struct Clip {
    chibi::Result result;
    int16_t *pcm;
    char input[210];
    chibi::yomi::Reading reading;
    bool fast, distilled;
    int64_t begin, end;
};
Clip clips[2];
Clip *last;
QueueHandle_t request, ready;
void producer(void *) {
    for (;;) {
        Clip *clip = nullptr;
        xQueueReceive(request, &clip, portMAX_DELAY);
        clip->begin = now();
        clip->reading = {};
        bool direct = !strncmp(clip->input, "S ", 2);
        bool ok = direct || chibi::yomi::read(clip->input + 2, clip->reading, clip->distilled);
        clip->result = ok ? chibi::speak(direct ? clip->input : clip->reading.phones, clip->fast, clip->distilled)
                          : chibi::Result{};
        clip->result.elapsed += clip->reading.us;
        clip->end = now();
        // speak reuses its own PCM storage. Keep the active speaker slot
        // immutable while the next utterance runs on the two CPUs.
        if (clip->result.samples)
            memcpy(clip->pcm, clip->result.pcm, clip->result.samples * 2);
        clip->result.pcm = clip->pcm;
        xQueueSend(ready, &clip, portMAX_DELAY);
    }
}
const char *phrase(int i) {
    static const char *texts[] = {"J こんにちは、あいろぐだよ。", "J おはよう！", "J 今日はいい天気ですね。"};
    return texts[i];
}
void submit(int slot, const char *input) {
    auto job = &clips[slot];
    job->fast = view.fast;
    job->distilled = view.distilled;
    snprintf(job->input, sizeof job->input, "%s", input);
    xQueueSend(request, &job, portMAX_DELAY);
}
void report() {
    const auto &r = last ? last->result : chibi::Result{};
    if (last && last->reading.us)
        printf("YOMI %s %s\n", last->reading.tokens, last->reading.phones);
    printf("TTS samples=%d us=%lld RTF=%.4f encoder=%lld prosody=%lld acoustic=%lld vocoder=%lld matrix=%lld "
           "attention=%lld min_ram=%u min_psram=%u yomi=%lld synth=%lld\n",
           r.samples, r.elapsed, r.rtf(), r.encoder, r.prosody, r.acoustic, r.vocoder, r.matrix, r.attention,
           unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
           unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM)), last ? last->reading.us : 0,
           r.elapsed - (last ? last->reading.us : 0));
    fflush(stdout);
}
void setLevel(int percent) {
    view.volume = percent;
    M5.Speaker.setVolume(rawVolume(percent));
    volumePanel(screen, percent);
    flush({300, 218, 168, 48});
}
Tap touch() {
    static Tap held = None;
    static int64_t repeatAt = 0;
    M5.update();
    auto t = M5.Touch.getDetail();
    if (!t.isPressed()) {
        held = None;
        return None;
    }
    auto key = hit(t.x, t.y);
    if (t.wasPressed()) {
        held = key;
        repeatAt = now() + 500 * ms;
    } else {
        if (held != key)
            held = None;
        if ((held != Louder && held != Quieter) || now() < repeatAt)
            return None;
        repeatAt = now() + 160 * ms;
    }
    if (key != Quieter && key != Louder)
        return key;
    int value = stepVolume(view.volume, key);
    if (value != view.volume)
        setLevel(value);
    return None;
}
// Keep only pose commands for the last run. A USB client can replay them
// with the same renderer; neither the serial port nor storage is on the hot path.
struct Frame {
    int at, age, duration;
    unsigned mouth;
    View ui;
};
Frame *frames;
int recorded;
constexpr int maxRecords = 480;
int64_t started;
void animate(int age, int duration = 0, unsigned mouth = 0) {
    draw(age, duration, mouth);
    if (recorded < maxRecords)
        frames[recorded++] = {int((now() - started) / ms), age, duration, mouth, view};
}
void trace() {
    for (int i = 0; i < recorded; i++) {
        auto &f = frames[i];
        auto &v = f.ui;
        printf("FRAME %d %d %d %u %d %d %d %d %d %d %lld %d\n", f.at, f.age, f.duration, f.mouth, v.who,
               v.distilled ? 3 : v.fast,
               v.continuous, v.preparing, v.selected, v.samples, v.elapsed, int(v.phase));
    }
    puts("END");
}
void run(int selected, bool play, bool sequence = false, const char *custom = nullptr) {
    last = nullptr;
    recorded = 0;
    view.continuous = sequence;
    view.samples = 0;
    view.elapsed = 0;
    view.phase = Thinking;
    view.selected = selected;
    view.preparing = false;
    controls();
    draw(0);
    started = now();
    submit(0, custom ? custom : phrase(selected));
    Clip *prepared = nullptr;
    bool cancel = false, failed = false, pending = true;
    int thoughtFrames = 0, spokenFrames = 0, mouthChanges = 0, concurrent = 0;
    int64_t overlap = 0;
    const int count = sequence ? 3 : 1;
    for (int part = 0; part < count; part++) {
        view.selected = sequence ? part : selected;
        if (!prepared) {
            view.phase = Thinking;
            auto wait = now();
            constexpr int period = 50;
            int64_t due = wait + period * ms;
            while (!xQueueReceive(ready, &prepared, pdMS_TO_TICKS(23))) {
                if (now() >= due) {
                    animate(int((now() - wait) / ms));
                    ++thoughtFrames;
                    due = wait + (thoughtFrames + 1) * period * ms;
                }
                if (touch() == All)
                    cancel = true;
            }
            pending = false;
        }
        if (cancel)
            break;
        last = prepared;
        prepared = nullptr;
        auto &r = last->result;
        if (!r.samples) {
            failed = true;
            puts("ERROR input");
            break;
        }
        report();
        view.samples += r.samples;
        view.elapsed += r.elapsed;
        if (!play)
            break;
        view.phase = Speaking;
        view.preparing = part + 1 < count;
        controls();
        if (!M5.Speaker.playRaw(r.pcm, r.samples, chibi::Rate, false, 1, 0)) {
            failed = true;
            puts("ERROR speaker");
            break;
        }
        int64_t start = now(), due = start, pollAt = start;
        if (view.preparing) {
            submit((part + 1) % 2, phrase(part + 1));
            pending = true;
        }
        unsigned previous = 0;
        int duration = r.samples / 24;
        while (M5.Speaker.isPlaying(0) || now() - start < duration * ms) {
            if (now() >= pollAt) {
                pollAt = now() + 24 * ms;
                if (touch() == All) {
                    cancel = true;
                    M5.Speaker.stop(0);
                    break;
                }
            }
            if (pending && xQueueReceive(ready, &prepared, 0)) {
                pending = false;
                view.preparing = false;
                controls();
            }
            if (now() >= due) {
                auto tick = now();
                int age = int((tick - start) / ms);
                unsigned shape = lips(r, age);
                mouthChanges += shape != previous;
                previous = shape;
                animate(age, duration, shape);
                ++spokenFrames;
                concurrent += pending;
                due = tick + (pending ? stepMs : 33) * ms;
            }
            vTaskDelay(3);
        }
        if (cancel)
            break;
        if (part + 1 < count) {
            auto stop = now();
            if (pending) {
                // Do not read the producer's timestamps until the completion
                // queue hands ownership back to the UI.
                while (!xQueueReceive(ready, &prepared, pdMS_TO_TICKS(23))) {
                    if (touch() == All)
                        cancel = true;
                    if (now() - lastDraw > 50 * ms) {
                        view.phase = Thinking;
                        animate(int((now() - stop) / ms));
                        ++thoughtFrames;
                    }
                    vTaskDelay(3);
                }
                pending = false;
            }
            overlap += std::max<int64_t>(0, std::min(stop, prepared->end) - std::max(start, prepared->begin));
        }
    }
    if (pending)
        xQueueReceive(ready, &prepared, portMAX_DELAY);
    while (M5.Speaker.isPlaying(0))
        vTaskDelay(3);
    view.preparing = false;
    view.phase = failed ? Error : (cancel || !play) ? Idle : Finished;
    if (cancel)
        view.selected = -1;
    idleSince = now();
    controls();
    animate(0);
    printf("STAGE who=%d count=%d frames=%d thinking=%d speaking=%d changes=%d parallel=%d overlap_us=%lld "
           "samples=%d us=%lld cancelled=%d\n",
           view.who, count, recorded, thoughtFrames, spokenFrames, mouthChanges, concurrent, overlap,
           view.samples, view.elapsed, cancel);
    puts("DONE");
}
void openEditor() {
    static Editor editor;
    auto paint = []() {
        editor.draw(screen);
        flush({0, 0, 480, 480});
    };
    paint();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(16));
        M5.update();
        auto t = M5.Touch.getDetail();
        if (!t.wasPressed())
            continue;
        int result = editor.key(t.x, t.y);
        if (result < 0) {
            controls();
            draw(0);
            return;
        }
        if (result > 0) {
            char message[128] = "J ";
            editor.utf8(message + 2);
            run(-1, true, false, message);
            return;
        }
        paint();
    }
}
void select(Tap action) {
    if (!CHIBI_DISTILL && action == Distilled) action = Full;
    if (action == Edit) {
        openEditor();
        return;
    }
    if (action == Fast || action == Full || action == Distilled) {
        view.fast = action != Full;
        view.distilled = action == Distilled;
    } else if (action == All) {
        run(0, true, true);
        return;
    } else if (action >= Hello && action <= Weather) {
        run(action - Hello, true);
        return;
    } else
        return;
    view.phase = Idle;
    view.selected = -1;
    view.continuous = false;
    view.elapsed = view.samples = 0;
    idleSince = now();
    controls();
    draw(0);
}
void command(const char *line) {
    if (!strcmp(line, "VOL") || !strncmp(line, "VOL ", 4)) {
        if (line[3]) {
            int n = 0;
            auto p = line + 4;
            for (; *p >= '0' && *p <= '9' && n <= 100; ++p)
                n = n * 10 + (*p - '0');
            if (*p || n > 100 || p == line + 4) {
                puts("ERROR volume");
                return;
            }
            setLevel(n);
        }
        printf("VOL %d raw=%d\n", view.volume, M5.Speaker.getVolume());
        return;
    }
    if (!strcmp(line, "C0")) {
        puts(line);
        return;
    }
    if (!strcmp(line, "ALL")) {
        select(All);
        return;
    }
    if (!strcmp(line, "TRACE")) {
        trace();
        return;
    }
    if (CHIBI_DISTILL && (!strcmp(line, "DISTILL") || !strcmp(line, "蒸留"))) {
        select(Distilled);
        puts(line);
        return;
    }
    if (!strcmp(line, "FAST") || !strcmp(line, "FULL")) {
        select(!strcmp(line, "FAST") ? Fast : Full);
        puts(line);
        return;
    }
    if (!strcmp(line, "?")) {
        printf("CHIBI 2 CoreP4X %s 1.0-dev " CHIBI_VOICE "\n", view.distilled ? "DISTILL" : view.fast ? "FAST" : "FULL");
        report();
        return;
    }
    if (!strcmp(line, "PCM") && last && last->result.samples) {
        char text[257];
        constexpr char digits[] = "0123456789abcdef";
        auto bytes = reinterpret_cast<const uint8_t *>(last->pcm);
        printf("PCM %d\n", last->result.samples);
        for (int i = 0; i < last->result.samples * 2; i += 128) {
            for (int j = 0; j < 128; j++) {
                text[j * 2] = digits[bytes[i + j] >> 4];
                text[j * 2 + 1] = digits[bytes[i + j] & 15];
            }
            text[256] = 0;
            puts(text);
        }
        puts("END");
        return;
    }
    if ((line[0] == 'B' || line[0] == 'P') && line[1] >= '0' && line[1] <= '2' && !line[2]) {
        run(line[1] - '0', line[0] == 'P');
        return;
    }
    if (!strncmp(line, "S ", 2) || !strncmp(line, "J ", 2) || !strncmp(line, "Y ", 2))
        run(-1, line[0] != 'Y', false, line);
    else
        puts("ERROR command");
}
bool initBoard() {
    auto cfg = M5.config();
    cfg.internal_mic = false;
    cfg.internal_spk = true;
    cfg.output_power = false;
    cfg.external_display_value = 0;
    M5.begin(cfg);
    auto *display = lcd.panel();
    if (M5.getBoard() != m5::board_t::board_M5CoreP4X || !display || lcd.getRotation() != 0 ||
        display->config().offset_rotation != 2 || lcd.width() != 480 || lcd.height() != 480 ||
        lcd.getColorDepth() != lgfx::color_depth_t::rgb565_nonswapped)
        return false;
    panelBuffer = static_cast<uint32_t *>(static_cast<lgfx::Panel_DSI *>(display)->config_detail().buffer);
    lcd.setBrightness(144);
    lcd.fillScreen(0x101a30u);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(3);
    lcd.drawString("Keshin2D + chibi-tts", 240, 240);
    screen = (uint16_t *)external(480 * 480 * 2);
    face = (uint16_t *)external(pixels * 2);
    cache = (uint16_t *)external(pixels * bankSize * 2);
    frames = (Frame *)external(sizeof(Frame) * maxRecords);
    if (!panelBuffer || !screen || !face || !cache || !frames || !stage::init(stage_assets))
        return false;
    for (int i = 0; i < 2; i++) {
        clips[i].pcm = (int16_t *)external(chibi::MaxFrames * chibi::Hop * 2);
        if (!clips[i].pcm)
            return false;
        if (i)
            continue;
        for (int j = 0; j < bankSize; j++) {
            if (j < poses)
                portrait(face, i, Thinking, 0, j * 50, 0, 0);
            else {
                int line = (j - poses) / steps;
                portrait(face, i, Speaking, line, (j - poses) % steps * stepMs, lineDuration(line), 0);
            }
            std::reverse_copy(face, face + pixels, pose(i, j));
            vTaskDelay(1);
        }
    }
    if (!chibi::init(chibi_weights))
        return false;
    if (!chibi::yomi::init([](int offset, void *dst, int bytes) {
            return yomi_store::read(offset, dst, bytes, [](const yomi_store::Part &p,
                                    uint32_t at, void *buf, uint32_t n) {
                auto part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                            static_cast<esp_partition_subtype_t>(0x42), p.label);
                return part && part->address == p.address && part->size == p.capacity &&
                       esp_partition_read(part, at, buf, n) == ESP_OK;
            });
        })) {
        puts("ERROR yomi model");
        return false;
    }
    request = xQueueCreate(1, sizeof(Clip *));
    ready = xQueueCreate(1, sizeof(Clip *));
    if (!request || !ready ||
        xTaskCreatePinnedToCore(producer, "chibi", 24576, nullptr, 2, nullptr, 0) != pdPASS)
        return false;
    M5.Speaker.setVolume(rawVolume(view.volume));
    return M5.Speaker.begin();
}
} // namespace
extern "C" void app_main() {
    auto usb = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    usb.tx_buffer_size = 4096;
    usb.rx_buffer_size = 1024;
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));
    usb_serial_jtag_vfs_use_driver();
    if (!initBoard()) {
        puts("ERROR board");
        lcd.drawString("Check model and board", 240, 285);
        return;
    }
    vTaskPrioritySet(nullptr, 4);
    select(Distilled);
    run(0, false);
    char input[208];
    unsigned used = 0;
    for (;;) {
        select(touch());
        if (now() - lastDraw >= 50000)
            draw(int(((now() - idleSince) / ms) % 3600000));
        char buf[128];
        int n = usb_serial_jtag_read_bytes(buf, sizeof buf, pdMS_TO_TICKS(8));
        for (int i = 0; i < n; i++) {
            if (buf[i] == '\r' || buf[i] == '\n') {
                if (used >= sizeof input)
                    puts("ERROR length");
                else if (used) {
                    input[used] = 0;
                    command(input);
                }
                used = 0;
            } else if (used < sizeof input)
                input[used++] = buf[i] ? buf[i] : '?';
        }
    }
}
