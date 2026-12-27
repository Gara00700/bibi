#include "sound.h"

#include <atomic>
#include <cmath>
#include <cstdint>

#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_bsp.h"
#include "nvs.h"

extern I2cMasterBus i2c_dev;

namespace {

constexpr char tag[] = "BIBI_SOUND";
constexpr int rate = 24000;
std::atomic_bool playing{false};
std::atomic_int level{3};  // loud by default: the speaker sits inside the case
constexpr int volumes[] = {0, 50, 70, 92};

// One note: a start and end pitch (a glide), length, loudness 0..100.
struct Note {
    int16_t hz0, hz1;
    int16_t ms;
    int8_t loud;
};

constexpr Note tap[] = {{1400, 1300, 28, 50}};
constexpr Note kiss[] = {{1500, 700, 70, 90}, {0, 0, 40, 0}, {1300, 900, 45, 60}};
constexpr Note hug[] = {{440, 440, 110, 70}, {554, 554, 110, 75}, {659, 659, 260, 80}};
constexpr Note laugh[] = {{900, 1000, 70, 70}, {0, 0, 50, 0}, {900, 1000, 70, 70}, {0, 0, 50, 0},
                          {1000, 1150, 110, 75}};
constexpr Note tune[] = {{523, 523, 120, 70}, {659, 659, 120, 70}, {784, 784, 120, 70}, {659, 659, 120, 65},
                         {880, 880, 220, 75}};
constexpr Note surprise[] = {{520, 520, 60, 70}, {1040, 1040, 140, 80}};
constexpr Note knock[] = {{180, 120, 45, 100}, {0, 0, 120, 0}, {180, 120, 45, 100}};
constexpr Note light[] = {{2200, 1800, 18, 70}, {0, 0, 60, 0}, {660, 990, 160, 55}};
constexpr Note heartbeat[] = {{70, 55, 90, 100}, {0, 0, 90, 0}, {60, 50, 120, 85}};
constexpr Note hello[] = {{784, 784, 90, 70}, {1047, 1047, 160, 75}};
constexpr Note sparkle[] = {{1319, 1319, 60, 55}, {1568, 1568, 60, 55}, {2093, 2093, 140, 50}};

struct Tune {
    const Note *notes;
    int count;
};
#define TUNE(x) {x, static_cast<int>(sizeof(x) / sizeof(x[0]))}
constexpr Tune tunes[] = {TUNE(tap), TUNE(kiss), TUNE(hug), TUNE(laugh), TUNE(tune), TUNE(surprise),
                          TUNE(knock), TUNE(light), TUNE(heartbeat), TUNE(hello), TUNE(sparkle)};

void play_task(void *argument) {
    const Tune &tune = tunes[reinterpret_cast<intptr_t>(argument)];
    i2s_chan_handle_t tx = nullptr;
    const audio_codec_ctrl_if_t *ctrl = nullptr;
    const audio_codec_data_if_t *data = nullptr;
    const audio_codec_gpio_if_t *gpio = nullptr;
    const audio_codec_if_t *codec = nullptr;
    esp_codec_dev_handle_t dev = nullptr;
    bool enabled = false, opened = false, ok = false;
    do {
        i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
        channel.auto_clear = true;
        if (i2s_new_channel(&channel, &tx, nullptr) != ESP_OK) break;
        i2s_std_config_t std_cfg = {};
        std_cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate);
        std_cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
        std_cfg.gpio_cfg.mclk = GPIO_NUM_38;
        std_cfg.gpio_cfg.bclk = GPIO_NUM_39;
        std_cfg.gpio_cfg.ws = GPIO_NUM_41;
        std_cfg.gpio_cfg.dout = GPIO_NUM_42;
        std_cfg.gpio_cfg.din = GPIO_NUM_NC;
        if (i2s_channel_init_std_mode(tx, &std_cfg) != ESP_OK || i2s_channel_enable(tx) != ESP_OK) break;
        enabled = true;
        audio_codec_i2c_cfg_t i2c = {};
        i2c.addr = ES8311_CODEC_DEFAULT_ADDR;
        i2c.bus_handle = i2c_dev.Get_I2cBusHandle();
        ctrl = audio_codec_new_i2c_ctrl(&i2c);
        audio_codec_i2s_cfg_t i2s = {};
        i2s.tx_handle = tx;
        data = audio_codec_new_i2s_data(&i2s);
        gpio = audio_codec_new_gpio();
        if (!ctrl || !data || !gpio) break;
        es8311_codec_cfg_t config = {};
        config.ctrl_if = ctrl;
        config.gpio_if = gpio;
        config.codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC;
        config.pa_pin = GPIO_NUM_46;
        config.use_mclk = true;
        codec = es8311_codec_new(&config);
        if (!codec) break;
        esp_codec_dev_cfg_t device = {};
        device.dev_type = ESP_CODEC_DEV_TYPE_OUT;
        device.codec_if = codec;
        device.data_if = data;
        dev = esp_codec_dev_new(&device);
        if (!dev) break;
        esp_codec_dev_sample_info_t sample = {};
        sample.sample_rate = rate;
        sample.bits_per_sample = 16;
        sample.channel = 2;
        if (esp_codec_dev_open(dev, &sample) != ESP_CODEC_DEV_OK) break;
        opened = true;
        const int lvl = level.load();
        if (esp_codec_dev_set_out_vol(dev, volumes[lvl < 0 ? 0 : lvl > 3 ? 3 : lvl]) != ESP_CODEC_DEV_OK) break;
        static int16_t pcm[240 * 2];
        float phase = 0;
        ok = true;
        for (int k = 0; k < tune.count; ++k) {
            const Note &note = tune.notes[k];
            const int total = note.ms * rate / 1000;
            for (int done = 0; done < total; done += 240) {
                for (int i = 0; i < 240; ++i) {
                    const int n = done + i;
                    int16_t value = 0;
                    if (note.hz0 && n < total) {
                        const float t = static_cast<float>(n) / total;
                        const float hz = note.hz0 + (note.hz1 - note.hz0) * t;
                        phase += 6.2831853f * hz / rate;
                        if (phase > 6.2831853f) phase -= 6.2831853f;
                        // Soft attack and release, no clicks.
                        const float env = fminf(1.0f, fminf(n / 120.0f, (total - n) / 240.0f));
                        // A little second harmonic makes small speakers sound warmer.
                        const float wave = sinf(phase) * 0.8f + sinf(2 * phase) * 0.2f;
                        value = static_cast<int16_t>(95.0f * note.loud * env * wave);  // up to ~9500 of 32767
                    }
                    pcm[2 * i] = pcm[2 * i + 1] = value;
                }
                if (esp_codec_dev_write(dev, pcm, sizeof(pcm)) != ESP_CODEC_DEV_OK) ok = false;
            }
        }
    } while (false);
    if (opened) esp_codec_dev_close(dev);
    if (dev) esp_codec_dev_delete(dev);
    if (codec) audio_codec_delete_codec_if(codec);
    if (gpio) audio_codec_delete_gpio_if(gpio);
    if (data) audio_codec_delete_data_if(data);
    if (ctrl) audio_codec_delete_ctrl_if(ctrl);
    if (enabled) i2s_channel_disable(tx);
    if (tx) i2s_del_channel(tx);
    if (!ok) ESP_LOGW(tag, "sound %d failed", static_cast<int>(reinterpret_cast<intptr_t>(argument)));
    playing.store(false);
    vTaskDelete(nullptr);
}

}  // namespace

void sound_init() {
    nvs_handle_t handle;
    if (nvs_open("bibi_home", NVS_READONLY, &handle) == ESP_OK) {
        uint8_t saved = 3;
        if (nvs_get_u8(handle, "sound", &saved) == ESP_OK && saved <= 3) level = saved;
        nvs_close(handle);
    }
}

int sound_level() { return level.load(); }

void sound_set_level(int value) {
    if (value < 0 || value > 3) return;
    level = value;
    nvs_handle_t handle;
    if (nvs_open("bibi_home", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_u8(handle, "sound", static_cast<uint8_t>(value));
    nvs_commit(handle);
    nvs_close(handle);
}

void sound_play(Sound sound) {
    if (level.load() == 0) return;
    const int index = static_cast<int>(sound);
    if (index < 0 || index >= static_cast<int>(sizeof(tunes) / sizeof(tunes[0]))) return;
    if (playing.exchange(true)) return;
    if (xTaskCreate(play_task, "bibi_sound", 6144, reinterpret_cast<void *>(static_cast<intptr_t>(index)), 3,
                    nullptr) != pdPASS)
        playing.store(false);
}
