#include <initializer_list>
#include <atomic>
#include "i2c_bsp.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cmath>

extern I2cMasterBus i2c_dev;
static std::atomic_bool playing{false};
static std::atomic_int speaker_volume{65};

struct Note { int hz; int ms; };
static constexpr Note touch_sound[] = {{720, 70}};
static constexpr Note happy_sound[] = {{660, 80}, {880, 90}, {1120, 130}};
static constexpr Note surprise_sound[] = {{520, 65}, {1040, 150}};
static constexpr Note angry_sound[] = {{240, 95}, {190, 110}, {150, 150}};
static constexpr Note sleep_sound[] = {{520, 100}, {390, 120}, {290, 180}};
static constexpr Note secret_sound[] = {{520, 70}, {780, 70}, {1040, 80}, {1320, 140}};
static constexpr Note curious_sound[] = {{620, 75}, {760, 100}};
static constexpr Note test_sound[] = {{660, 120}, {880, 120}, {1100, 120}, {0, 50}};

void set_speaker_volume(int value) { speaker_volume.store(value); }

static void speaker_task(void *argument) {
    const int sound = static_cast<int>(reinterpret_cast<intptr_t>(argument));
    constexpr int rate = 24000;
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
        if (i2s_channel_init_std_mode(tx, &std_cfg) != ESP_OK ||
            i2s_channel_enable(tx) != ESP_OK) break;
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
        if (esp_codec_dev_set_out_vol(dev, speaker_volume.load()) != ESP_CODEC_DEV_OK) break;
        const Note *notes = touch_sound;
        size_t note_count = sizeof(touch_sound) / sizeof(touch_sound[0]);
        switch (sound) {
            case 1: notes = happy_sound; note_count = sizeof(happy_sound) / sizeof(happy_sound[0]); break;
            case 2: notes = surprise_sound; note_count = sizeof(surprise_sound) / sizeof(surprise_sound[0]); break;
            case 3: notes = angry_sound; note_count = sizeof(angry_sound) / sizeof(angry_sound[0]); break;
            case 4: notes = sleep_sound; note_count = sizeof(sleep_sound) / sizeof(sleep_sound[0]); break;
            case 5: notes = secret_sound; note_count = sizeof(secret_sound) / sizeof(secret_sound[0]); break;
            case 6: notes = curious_sound; note_count = sizeof(curious_sound) / sizeof(curious_sound[0]); break;
            case 7: notes = test_sound; note_count = sizeof(test_sound) / sizeof(test_sound[0]); break;
            default: break;
        }
        int16_t pcm[240 * 2];
        ok = true;
        for (size_t note_index = 0; note_index < note_count; ++note_index) {
            const int hz = notes[note_index].hz;
            const int blocks = notes[note_index].ms < 10 ? 1 : notes[note_index].ms / 10;
            for (int block = 0; block < blocks; ++block) {
                for (int i = 0; i < 240; ++i) {
                    const int n = block * 240 + i;
                    const int total = blocks * 240;
                    const float env = fminf(1.0f, fminf(static_cast<float>(n),
                        static_cast<float>(total - 1 - n)) / 180.0f);
                    const auto value = hz ? static_cast<int16_t>(4800 * env * sinf(6.2831853f * hz * n / rate)) : 0;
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
    ESP_LOGI("SPEAKER", "BIBI sound %d: %s", sound, ok ? "sent" : "failed");
    playing.store(false);
    vTaskDelete(nullptr);
}

void start_bibi_sound(int sound) {
    if (speaker_volume.load() == 0) return;
    if (playing.exchange(true)) return;
    if (xTaskCreate(speaker_task, "bibi_sound", 6144,
        reinterpret_cast<void *>(static_cast<intptr_t>(sound)), 2, nullptr) != pdPASS)
        playing.store(false);
}

void start_speaker_test() { start_bibi_sound(7); }
