# KSDR 0.2.0 build report

ESP-IDF v5.5.5 and Espressif GCC 14.2.0 compiled the ESP32-P4 firmware. The delivered app-only image is **2,048,864 bytes**. It fits the launcher verifier’s 4 MiB limit with about 51% to spare. The BSVV offline verifier accepted all eight segments, the image checksum and the appended SHA-256.

The build selects ESP-Hosted 2.12.9, esp_wifi_remote 1.6.1, C5, four-bit SDIO slot 1 with the KSDIY pinout, and HTTPS. The standalone flash map is unchanged from 0.1.0. Use the app-only image for BSVV.

Existing generated-I/Q DSP tests passed. The host LVGL build rendered two screen orientations and fourteen additional screens. Browser automation ran the sign-in and password-change frontend with fixture endpoints and captured four screens. The screenshot gallery labels the data as simulated. C5 association, TLS interoperability on the device, live RF and card recording still require board testing.
