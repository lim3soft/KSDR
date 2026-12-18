# KSDR 0.2.5 keyboard maintenance build

Wi-Fi and LoRaWAN keyboards explicitly use LVGL Montserrat 16 for key labels. The BSP theme's myFont_24 lacks the private-use codepoints for backspace, enter, OK, left, right and the keyboard control. The native LVGL maps, key sizes, modes and callbacks are unchanged.

The UI snapshot executable uses the real BSP theme font and checks the effective key font for all six non-placeholder glyphs. It exercises the manual Wi-Fi form, scanned-network password form, and LoRaWAN session form. The same keyboard glyph checks run in landscape and portrait. Screenshots are host fixture renders. Device touch behaviour and display rendering still need board validation.

This build also includes the Wi-Fi startup and retry changes in the [0.2.4 build report](build-report-0.2.4.md). Install the ESP32-P4 app image through BSVV Launcher. The checksums and image verification report identify the verified build.
