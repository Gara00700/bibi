// BIBI's sounds: short sine melodies through the ES8311 codec.
//
// One task owns the speaker. The codec and amplifier stay on while sounds keep
// coming and switch off after a few quiet seconds, so taps play instantly. A
// new sound cuts the current one short instead of being dropped.
#include <initializer_list>
#include <algorithm>
#include <atomic>
#include <iterator>
#include <cmath>
#include "i2c_bsp.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

extern I2cMasterBus i2c_dev;

namespace {

constexpr const char *TAG = "SPEAKER";
constexpr int rate = 24000;
constexpr int block_frames = 240;                 // 10 ms per write
constexpr int fade_frames = 180;                  // 7.5 ms attack and release
constexpr TickType_t idle_close = pdMS_TO_TICKS(3000);
// Above the LVGL task (5) so screen redraws can't starve the I2S buffer, on the
// core away from LVGL. Each block takes a few microseconds to compute.
constexpr UBaseType_t task_priority = 6;
constexpr BaseType_t task_core = 0;

struct Note { int hz; int ms; };
struct Melody { const Note *notes; size_t count; };

constexpr Note touch_sound[] = {{720, 70}};
constexpr Note happy_sound[] = {{660, 80}, {880, 90}, {1120, 130}};
constexpr Note surprise_sound[] = {{520, 65}, {1040, 150}};
constexpr Note angry_sound[] = {{240, 95}, {190, 110}, {150, 150}};
constexpr Note sleep_sound[] = {{520, 100}, {390, 120}, {290, 180}};
constexpr Note secret_sound[] = {{520, 70}, {780, 70}, {1040, 80}, {1320, 140}};
constexpr Note curious_sound[] = {{620, 75}, {760, 100}};
constexpr Note test_sound[] = {{660, 120}, {880, 120}, {1100, 120}};
constexpr Note eat_sound[] = {{430, 50}, {0, 70}, {470, 50}, {0, 70}, {430, 50}, {0, 70}, {520, 90}};
constexpr Note refuse_sound[] = {{330, 90}, {0, 40}, {280, 140}};
constexpr Note sad_sound[] = {{660, 160}, {560, 160}, {470, 180}, {390, 320}};
constexpr Note splash_sound[] = {{900, 40}, {1200, 40}, {1500, 50}, {0, 50}, {1100, 40}, {1400, 60}};

template <size_t N> constexpr Melody melody(const Note (&notes)[N]) { return {notes, N}; }
constexpr Melody melodies[] = {
    melody(touch_sound), melody(happy_sound), melody(surprise_sound), melody(angry_sound),
    melody(sleep_sound), melody(secret_sound), melody(curious_sound), melody(test_sound),
    melody(eat_sound), melody(refuse_sound), melody(sad_sound), melody(splash_sound),
};

std::atomic_int speaker_volume{65};
QueueHandle_t requests = nullptr;

i2s_chan_handle_t tx = nullptr;
const audio_codec_ctrl_if_t *ctrl = nullptr;
const audio_codec_data_if_t *data = nullptr;
const audio_codec_gpio_if_t *gpio = nullptr;
const audio_codec_if_t *codec = nullptr;
esp_codec_dev_handle_t dev = nullptr;
bool opened = false;
int applied_volume = -1;
int16_t pcm[block_frames * 2];

void write_block() {
    if (esp_codec_dev_write(dev, pcm, sizeof(pcm)) != ESP_CODEC_DEV_OK)
        ESP_LOGW(TAG, "write failed");
}

void write_silence(int ms) {
    std::fill(std::begin(pcm), std::end(pcm), 0);
    for (int i = 0; i < ms / 10; ++i) write_block();
}

void release_output() {
    if (opened) esp_codec_dev_close(dev);
    if (dev) esp_codec_dev_delete(dev);
    if (codec) audio_codec_delete_codec_if(codec);
    if (gpio) audio_codec_delete_gpio_if(gpio);
    if (data) audio_codec_delete_data_if(data);
    if (ctrl) audio_codec_delete_ctrl_if(ctrl);
    if (tx) {
        i2s_channel_disable(tx);
        i2s_del_channel(tx);
    }
    tx = nullptr; ctrl = nullptr; data = nullptr; gpio = nullptr; codec = nullptr; dev = nullptr;
    opened = false;
    applied_volume = -1;
}

bool open_output() {
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.auto_clear = true;
    channel.dma_desc_num = 8;                // 80 ms of buffered audio
    channel.dma_frame_num = block_frames;
    if (i2s_new_channel(&channel, &tx, nullptr) != ESP_OK) { tx = nullptr; return false; }
    i2s_std_config_t std_cfg = {};
    std_cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate);
    std_cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    std_cfg.gpio_cfg.mclk = GPIO_NUM_38;
    std_cfg.gpio_cfg.bclk = GPIO_NUM_39;
    std_cfg.gpio_cfg.ws = GPIO_NUM_41;
    std_cfg.gpio_cfg.dout = GPIO_NUM_42;
    std_cfg.gpio_cfg.din = GPIO_NUM_NC;
    if (i2s_channel_init_std_mode(tx, &std_cfg) != ESP_OK || i2s_channel_enable(tx) != ESP_OK) return false;

    audio_codec_i2c_cfg_t i2c = {};
    i2c.addr = ES8311_CODEC_DEFAULT_ADDR;
    i2c.bus_handle = i2c_dev.Get_I2cBusHandle();
    ctrl = audio_codec_new_i2c_ctrl(&i2c);
    audio_codec_i2s_cfg_t i2s = {};
    i2s.tx_handle = tx;
    data = audio_codec_new_i2s_data(&i2s);
    gpio = audio_codec_new_gpio();
    if (!ctrl || !data || !gpio) return false;
    es8311_codec_cfg_t config = {};
    config.ctrl_if = ctrl;
    config.gpio_if = gpio;
    config.codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC;
    config.pa_pin = GPIO_NUM_46;
    config.use_mclk = true;
    codec = es8311_codec_new(&config);
    if (!codec) return false;
    esp_codec_dev_cfg_t device = {};
    device.dev_type = ESP_CODEC_DEV_TYPE_OUT;
    device.codec_if = codec;
    device.data_if = data;
    dev = esp_codec_dev_new(&device);
    if (!dev) return false;
    esp_codec_dev_sample_info_t sample = {};
    sample.sample_rate = rate;
    sample.bits_per_sample = 16;
    sample.channel = 2;
    if (esp_codec_dev_open(dev, &sample) != ESP_CODEC_DEV_OK) return false;
    opened = true;
    // The amplifier needs a moment after power-up; without this lead-in the
    // first note starts clipped.
    write_silence(30);
    return true;
}

// Plays a melody. Returns early with a short fade when another request arrives.
void play(const Melody &tune) {
    for (size_t index = 0; index < tune.count; ++index) {
        const Note &note = tune.notes[index];
        const int total = std::max(1, note.ms / 10) * block_frames;
        const float step = 6.2831853f * note.hz / rate;
        float phase = 0;
        for (int start = 0; start < total; start += block_frames) {
            const bool cut = uxQueueMessagesWaiting(requests) > 0;
            for (int i = 0; i < block_frames; ++i) {
                const int n = start + i;
                float env = std::fmin(1.0f, std::fmin(static_cast<float>(n), static_cast<float>(total - 1 - n)) / fade_frames);
                if (cut) env = std::fmin(env, static_cast<float>(block_frames - 1 - i) / block_frames);
                const auto value = static_cast<int16_t>(4800 * env * std::sin(phase));
                phase += step;
                if (phase > 6.2831853f) phase -= 6.2831853f;
                pcm[2 * i] = pcm[2 * i + 1] = value;
            }
            write_block();
            if (cut) return;
        }
    }
}

void speaker_task(void *) {
    int sound = 0;
    for (;;) {
        if (xQueueReceive(requests, &sound, opened ? idle_close : portMAX_DELAY) != pdTRUE) {
            // Quiet for a while: let the buffered tail play out, then power down.
            write_silence(100);
            release_output();
            continue;
        }
        if (speaker_volume.load() == 0) continue;
        if (!opened && !open_output()) {
            ESP_LOGW(TAG, "speaker unavailable");
            release_output();
            continue;
        }
        const int volume = speaker_volume.load();
        if (volume != applied_volume && esp_codec_dev_set_out_vol(dev, volume) == ESP_CODEC_DEV_OK)
            applied_volume = volume;
        if (sound < 0 || sound >= static_cast<int>(std::size(melodies))) sound = 0;
        play(melodies[sound]);
    }
}

}  // namespace

void set_speaker_volume(int value) { speaker_volume.store(value); }

// Safe to call from any task, including LVGL callbacks; never blocks.
void start_bibi_sound(int sound) {
    if (speaker_volume.load() == 0) return;
    if (!requests) {
        requests = xQueueCreate(1, sizeof(int));
        if (!requests) return;
        if (xTaskCreatePinnedToCore(speaker_task, "bibi_sound", 4096, nullptr, task_priority, nullptr, task_core) != pdPASS) {
            vQueueDelete(requests);
            requests = nullptr;
            return;
        }
    }
    xQueueOverwrite(requests, &sound);
}

void start_speaker_test() { start_bibi_sound(7); }
