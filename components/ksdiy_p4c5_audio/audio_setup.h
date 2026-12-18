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
#pragma once

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2c_types.h"
#include "driver/i2s_std.h"
#include "driver/i2s_tdm.h"
#include "esp_codec_dev.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

extern i2s_chan_handle_t tx_handle_;
extern i2s_chan_handle_t rx_handle_;
extern esp_codec_dev_handle_t output_dev_;
extern esp_codec_dev_handle_t input_dev_;

/**
 * @param bus_handle_out 输出：供 audio_codec_init 使用的 I2C master 句柄
 * @param external_bus 非 NULL 时复用该总线（须已由应用创建，例如与触摸共用）；为 NULL 时在 GPIO7/8 上创建 I2C_NUM_1
 * @param codec_i2c_port 与总线对应的控制器端口号（复用触摸总线时一般为 I2C_NUM_0；独立总线为 I2C_NUM_1）
 */
esp_err_t audio_bus_init(i2c_master_bus_handle_t *bus_handle_out,
                         i2c_master_bus_handle_t external_bus,
                         i2c_port_t codec_i2c_port);
void audio_probe_i2c_devices(i2c_master_bus_handle_t bus_handle);
esp_err_t audio_create_duplex_channels(gpio_num_t mclk,
                                       gpio_num_t bclk,
                                       gpio_num_t ws,
                                       gpio_num_t dout,
                                       gpio_num_t din);
/** 仅 ES8311 播放（无 ES7210 RX），避免 MP3 44.1kHz 与麦 16kHz 冲突 */
esp_err_t audio_create_playback_tx_only(gpio_num_t mclk,
                                        gpio_num_t bclk,
                                        gpio_num_t ws,
                                        gpio_num_t dout,
                                        uint32_t sample_rate_hz);
esp_err_t audio_codec_init(i2c_master_bus_handle_t bus_handle);
esp_err_t audio_codec_init_playback_only(i2c_master_bus_handle_t bus_handle,
                                         const esp_codec_dev_sample_info_t *fs_out);
esp_err_t audio_output_reconfigure(const esp_codec_dev_sample_info_t *fs);
esp_err_t audio_input_reconfigure(const esp_codec_dev_sample_info_t *fs);
/** 双工：同时切换 ES8311(播放) / ES7210(采集) 采样率；fs_in 为 NULL 时与 fs_out 相同 */
esp_err_t audio_codec_set_fs(const esp_codec_dev_sample_info_t *fs_out,
                             const esp_codec_dev_sample_info_t *fs_in);
esp_err_t audio_start_echo_task(void);

#ifdef __cplusplus
}
#endif
