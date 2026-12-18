idf_component_register(SRCS "main.c" "board.c" "receiver.c" "dsp.c" "ui.c" "recorder.c" "portal.c" "portal_tls.c" "rtl_tcp.c" "lora.c" "lorawan.c" "aprs.c" "digital.cpp"
                       INCLUDE_DIRS "."
                       REQUIRES pmic_axp2101 ksdiy_p4c5_bsp ksdiy_p4c5_audio esp_rtl_sdr nvs_flash esp_timer fatfs sdmmc esp_wifi esp_event esp_netif esp_http_server esp_https_server esp_hw_support esp_app_format mbedtls dsdcc lorarx
                       EMBED_FILES "portal.html")
