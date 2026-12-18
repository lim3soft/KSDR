/*
 * SPDX-FileCopyrightText: 2024-2026 Kevincoooool
 * SPDX-License-Identifier: Apache-2.0
 *
 * KSDIY ESP32-P4/C5 Development Board
 * Author : Kevincoooool (https://github.com/kevincoooool)
 * Store  : 淘宝店铺「酷世DIY」
 * GitHub : https://github.com/kevincoooool/ESP32P4_KSDIY
 *
 * 未经授权禁止用于商业倒卖。本代码仅供酷世DIY开发板用户学习使用。
 */
/*
 * KSDIY - ESP32-P4 / ESP32-C5 development boards
 * Author: Kevincoooool - https://github.com/kevincoooool
 * SPDX-License-Identifier: Apache-2.0
 */
#include "ksdiy_p4c5_audio.h"

#include "audio_setup.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

#define TAG "I2S_CODEC"

#define PA_GPIO_NUM GPIO_NUM_3
#define AUDIO_I2S_GPIO_MCLK GPIO_NUM_13
#define AUDIO_I2S_GPIO_WS GPIO_NUM_10
#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_12
#define AUDIO_I2S_GPIO_DIN GPIO_NUM_11
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_9

void Codec_I2S_init(i2c_master_bus_handle_t i2c_bus, i2c_port_t i2c_port)
{
    i2c_master_bus_handle_t bus = NULL;
    ESP_ERROR_CHECK(audio_bus_init(&bus, i2c_bus, i2c_port));
    audio_probe_i2c_devices(bus);

    /* AXP2101 上电与 I2C 从机已在 ksdiy_lvgl_port_init 中完成，此处只做 I2S + codec */

    ESP_ERROR_CHECK(audio_create_duplex_channels(
        AUDIO_I2S_GPIO_MCLK,
        AUDIO_I2S_GPIO_BCLK,
        AUDIO_I2S_GPIO_WS,
        AUDIO_I2S_GPIO_DOUT,
        AUDIO_I2S_GPIO_DIN));
    ESP_ERROR_CHECK(audio_codec_init(bus));

    esp_rom_gpio_pad_select_gpio(PA_GPIO_NUM);
    gpio_set_direction(PA_GPIO_NUM, GPIO_MODE_OUTPUT);
    gpio_set_level(PA_GPIO_NUM, 1);

    ESP_LOGI(TAG, "Audio pipeline ready");
}

void Codec_I2S_init_playback_only(i2c_master_bus_handle_t i2c_bus, i2c_port_t i2c_port)
{
    i2c_master_bus_handle_t bus = NULL;
    ESP_ERROR_CHECK(audio_bus_init(&bus, i2c_bus, i2c_port));
    audio_probe_i2c_devices(bus);

    ESP_ERROR_CHECK(audio_create_playback_tx_only(
        AUDIO_I2S_GPIO_MCLK,
        AUDIO_I2S_GPIO_BCLK,
        AUDIO_I2S_GPIO_WS,
        AUDIO_I2S_GPIO_DOUT,
        44100));

    esp_codec_dev_sample_info_t fs = {
        .bits_per_sample = 16,
        .channel = 1,
        .channel_mask = ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0),
        .sample_rate = 44100,
        .mclk_multiple = 0,
    };
    ESP_ERROR_CHECK(audio_codec_init_playback_only(bus, &fs));

    esp_rom_gpio_pad_select_gpio(PA_GPIO_NUM);
    gpio_set_direction(PA_GPIO_NUM, GPIO_MODE_OUTPUT);
    gpio_set_level(PA_GPIO_NUM, 1);

    ESP_LOGI(TAG, "Playback-only mono @ 44.1kHz");
}
