idf_component_register(
    SRCS "audio_setup.c" "board_audio_codec.c"
    INCLUDE_DIRS "."
    REQUIRES esp_codec_dev esp_driver_i2c esp_driver_i2s esp_driver_gpio freertos esp_rom
)
