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
/*
 * KSDIY - ESP32-P4 / ESP32-C5 development boards
 * Author: Kevincoooool - https://github.com/kevincoooool
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * @file ksdiy_p4c5_audio.h
 * @brief KSDIY 板载 ES8311/ES7210 + I2S 双工初始化
 */
#pragma once

#include "driver/i2c_master.h"
#include "driver/i2c_types.h"
#include "audio_setup.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化板载音频链路（I2S + ES8311/ES7210 + PA）
 *
 * @param i2c_bus 与触摸共用的 I2C master（须先 ksdiy_lvgl_port_init，其内已完成 AXP2101 上电与本总线创建）；无屏场景传 NULL 并传 I2C_NUM_1 由本模块自建总线
 * @param i2c_port 与 i2c_bus 对应的端口号（共用触摸总线时为 I2C_NUM_0）
 */
void Codec_I2S_init(i2c_master_bus_handle_t i2c_bus, i2c_port_t i2c_port);

/** MP3 等纯播放：仅 DAC 通路，默认 44.1kHz 立体声 */
void Codec_I2S_init_playback_only(i2c_master_bus_handle_t i2c_bus, i2c_port_t i2c_port);

/** KSDIY 推荐入口（与 Codec_I2S_init 相同） */
static inline void ksdiy_board_audio_init(i2c_master_bus_handle_t i2c_bus, i2c_port_t i2c_port)
{
    Codec_I2S_init(i2c_bus, i2c_port);
}

#ifdef __cplusplus
}
#endif
