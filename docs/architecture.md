# Hardware and implementation baseline

| Interface | Evidence | KSDR baseline |
|---|---|---|
| P4 | BSVV Launcher board logs, PCB marked 20260827 | Rev 3.2 profile, 400 MHz, 16 MiB QIO flash, 32 MiB PSRAM configured in hex mode at 80 MHz |
| Display | KSDIY BSP 1.3.2 source | ST7102, 480 × 800 MIPI DSI RGB565, rotate at BSP startup |
| Touch | BSP and launcher logs | ST7123 on shared I2C0, SDA 7, SCL 8, IRQ 23. BSP handles transform |
| Power | BSP and launcher logs | AXP2101, panel reset 22, backlight 6. USB VBUS current headroom still requires bench verification |
| Audio | Vendor KSDIY audio component in Meeting Desk | ES8311 DAC, playback-only I2S, MCLK 13, BCLK 12, WS 10, DOUT 9, amp 3. Reuse board wiring and codec setup |
| USB RF | esp-rtl-sdr measured P4 path | High-speed native USB host, Blog V4 R828D profile and HF upconverter. Verify on this PCB with genuine dongle |
| C5 | Existing launcher and Meeting Desk | ESP-Hosted over SDIO slot 1, CLK 18, CMD 19, D0–D3 14–17, reset 54. Keep existing C5 firmware |
| microSD | Launcher source | SDMMC slot 0, pins 39–44 and LDO 4. Card mount pending bench test |
| Console | Launcher reference | UART0 at 115200 through board USB-TTL connector |
| Launcher | BSVV Launcher documentation | App-only images up to 4 MiB; launcher snapshots default NVS. KSDR uses default NVS, no private partitions. Validate install on device before distributing a launcher release |

The local SDK inventory initially contained 5.5.3 and 6.1.1. Use 5.5.5 to match the working KSDIY projects. No serial device was available. Read local launcher and Meeting Desk sources, including the pinned BSP, vendor audio and hosted transport settings. The shared ChatGPT reference did not load through the web tool.

## Reference decisions

- [KSDIY vendor source](https://github.com/kevincoooool/ESP32P4_KSDIY) and [registry BSP](https://components.espressif.com/components/kevincoooool/ksdiy_p4c5_bsp) provide board initialization. Registry lists 1.3.3, with 1.3.2 pinned to the launcher baseline.
- [esp-rtl-sdr](https://github.com/hardcoreerik/esp-rtl-sdr) v0.9.3, commit 31a159df4f006a837d5041029bc6d1bc63520234, AGPL-3.0-only, is a native IDF 5.5+ driver. Use its V4-specific profile and bounded pull delivery.
- [Tab5 SDR](https://github.com/hardparking/tab5-sdr) and [OrcSDR](https://theorc.dev/sdr/) demonstrate standalone reception on P4. OrcSDR v0.6.0 uses driver 0.9.3 and IDF 5.5.4. Tab5 audio, display and board power setup are board-specific.
- [John-ODell P4 SDR](https://github.com/John-ODell/esp32-p4-rtl-sdr) demonstrates spectrum/ADS-B on another P4 board. [r4d10n P4 RTL-SDR](https://github.com/r4d10n/esp32p4-wifi-rtlsdr) is an RTL-TCP reference. Neither is a board-support dependency.
- [RTL-SDR Blog driver](https://github.com/rtlsdrblog/rtl-sdr-blog) is the desktop V4 behavioral reference. USB transport stays native IDF.
- [ESP-DSP](https://github.com/espressif/esp-dsp) is the candidate for optimized FFT. Start with a portable implementation so generated-IQ tests exercise the same code on the host.
- [OpenWebRX](https://github.com/jketterl/openwebrx) and [SDR++](https://github.com/AlexandreRouma/SDRPlusPlus) inform interaction and interoperability. No source integration.
- [LVGL](https://github.com/lvgl/lvgl) 9.5.0 (MIT), [ESP-Hosted](https://github.com/espressif/esp-hosted-mcu) host 2.12.9 and [ESP-IDF](https://github.com/espressif/esp-idf) 5.5.5 (Apache-2.0) are the board software baseline.

## Implementation order

One radio task owns the dongle and applies settings. The USB client feeds a bounded I/Q ring. An independent audio task consumes bounded PCM blocks, prioritizing the speaker over display refresh. The UI sends validated settings and reads synchronized status and FFT snapshots. Persist small settings with a delay. Generated I/Q enters the same DSP pipeline through a separately identified launch option. Validate this path and the real USB/audio/touch workflow before expanding to scanning, storage, network and decoders. Add WebSDR and RTL-TCP as separate bounded consumers of conditioned and raw streams, respectively.

## Board documentation cross-check

The public hardware guide specifies GPIO20 as the USB host 5 V boost enable. The existing KSDIY YouTube BSP identifies that signal as active-high and associates it with Type-A VBUS. KSDR enables it in the board layer before starting the USB host. Neither source establishes the continuous USB current margin on the target PCB. The vendor page shows revision 20260521. The launcher’s hardware logs describe revision 20260827. KSDR targets the latter baseline.

- [KSDIY hardware guide](https://ksdiy.top/tutorials/idf-esp32p4-c5%E5%BC%80%E5%8F%91%E6%9D%BF%E4%BB%8B%E7%BB%8D)
- [KSDIY BSP 1.3.2](https://components.espressif.com/components/kevincoooool/ksdiy_p4c5_bsp/versions/1.3.2/readme)
- [ESP-IDF v5.5.5](https://github.com/espressif/esp-idf/tree/v5.5.5)
