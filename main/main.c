#include "receiver.h"
#include "recorder.h"
#include "portal.h"
#include "ksdiy_lvgl_port.h"
#include "esp_log.h"
#include "esp_system.h"
#include "nvs_flash.h"

void app_main(void)
{
    ESP_LOGI("ksdr", "Boot reset reason=%d", (int)esp_reset_reason());
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) ESP_LOGW("ksdr", "Settings storage unavailable: %s", esp_err_to_name(err));
    // Initialize state before starting LVGL so a saved orientation can be applied at boot.
    nvs_handle_t nvs;
    uint8_t portrait = 0;
    if (nvs_open("ksdr", NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_u8(nvs, "portrait", &portrait);
        nvs_close(nvs);
    }
    ESP_ERROR_CHECK(ksdiy_lvgl_port_set_rotation(portrait == 1 ? 0 : 90));
    ksdiy_lvgl_port_init();
    recorder_init();
    err = board_audio_start();
    if (err != ESP_OK) ESP_LOGE("ksdr", "Speaker unavailable: %s", esp_err_to_name(err));
    ESP_ERROR_CHECK(receiver_init(err == ESP_OK));
    portal_init();
    ui_start();
}
