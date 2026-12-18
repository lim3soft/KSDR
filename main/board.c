#include "receiver.h"
#include "audio_setup.h"
#include "ksdiy_lvgl_port.h"
#include "esp_check.h"
#include "axp2101.h"
#include "axp2101_registers.h"

// Playback-only wiring from the vendor KSDIY P4C5 audio component.
esp_err_t board_audio_start(void)
{
    static const char *tag = "ksdr_audio";
    i2c_master_bus_handle_t bus = NULL;
    ESP_RETURN_ON_ERROR(audio_bus_init(&bus, touch_i2c_bus_, I2C_NUM_0), tag, "I2C");
    ESP_RETURN_ON_ERROR(audio_create_playback_tx_only(GPIO_NUM_13, GPIO_NUM_12, GPIO_NUM_10,
                                                     GPIO_NUM_9, KSDR_AUDIO_RATE), tag, "I2S");
    const esp_codec_dev_sample_info_t format = {
        .bits_per_sample = 16, .channel = 1, .channel_mask = ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0),
        .sample_rate = KSDR_AUDIO_RATE,
    };
    ESP_RETURN_ON_ERROR(audio_codec_init_playback_only(bus, &format), tag, "ES8311");
    ESP_RETURN_ON_ERROR(gpio_set_direction(GPIO_NUM_3, GPIO_MODE_OUTPUT), tag, "Amplifier GPIO");
    return gpio_set_level(GPIO_NUM_3, 1);
}

esp_err_t board_usb_power(bool enabled)
{
    // KSDIY HS-USB Type-A VBUS uses the active-high SY7088 boost enable.
    const gpio_config_t boost = {.pin_bit_mask = 1ULL << GPIO_NUM_20, .mode = GPIO_MODE_OUTPUT};
    esp_err_t err = gpio_config(&boost);
    return err == ESP_OK ? gpio_set_level(GPIO_NUM_20, enabled) : err;
}

// The display BSP initializes the AXP2101 on the shared I2C bus.
esp_err_t board_power_key_init(void)
{
    static const char *tag = "ksdr_power";
    ESP_RETURN_ON_ERROR(axp2101_check_chip_id(), tag, "PMIC unavailable");
    ESP_RETURN_ON_ERROR(axp2101_set_irq_status_1(BIT(3)), tag, "Clear power key event");
    return axp2101_enable_irq(AXP2101_IRQ_PWR_KEY_SHORT_PRESS);
}

bool board_power_key_pressed(void)
{
    uint8_t status;
    return axp2101_get_irq_status_1(&status) == ESP_OK && (status & BIT(3)) &&
           axp2101_set_irq_status_1(BIT(3)) == ESP_OK;
}
