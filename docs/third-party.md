# Third-party components

KSDR application sources use AGPL-3.0-only. Dependencies retain their separate notices. Exact component versions and content hashes are recorded in `dependencies.lock`; license notices from the resolved packages are in `licenses/`. The table includes packages resolved transitively by the BSP or LVGL adapter even when KSDR does not call their optional APIs.

| Components | License according to resolved source | Use or origin |
|---|---|---|
| esp-rtl-sdr 0.9.3 | AGPL-3.0-only | Native RTL2832U USB stack and Blog V4/R828D and V4 Lite/R828S. Vendored from commit `31a159df4f006a837d5041029bc6d1bc63520234`. KSDR skips callback-only I/Q buffers in read-only mode and adds allocation logs. See the component’s `LICENSE` and `LICENSING.md`. |
| KSDIY P4C5 BSP 1.3.2, ST7102 1.0.4, AXP2101 1.1.2 | Apache-2.0 per package | Display, touch adapter setup and board rails. Registry packages are unchanged. |
| KSDIY P4C5 audio 1.0.0 | Included Apache-2.0 license and original vendor file headers | Vendored from the existing Meeting Desk project. KSDR passes a mutable local sample-info copy to codec API 1.6.2. KSDR’s own board adapter uses the vendor playback-only functions at 48 kHz. |
| ESP-IDF 5.5.5 | Apache-2.0 with individual component notices | Platform, USB Host, FreeRTOS, I2S, NVS and build tools. |
| LVGL 9.5.0 | MIT with individual font/asset notices | Native graphics and touch widgets. |
| Espressif codec, touch, LVGL adapter, cam sensor, H264, SCCB, mmap assets, LV filesystem, LV decoder, button, knob and CMake utilities | Apache-2.0 per package | Board audio and touch; other optional transitive dependencies resolved by the official BSP/adapter graph. |
| Espressif esp_ipa, esp_video, esp_new_jpeg | ESPRESSIF MIT License per package | Transitive dependencies under their component-specific license notices. |
| FreeType, libpng, QOI, zlib | FreeType licensing options, libpng license, MIT, zlib license respectively | Transitive graphics components. Read the resolved packages for individual file licenses. |

The KSDIY audio source headers include an additional vendor notice about commercial resale. Preserve it and confirm redistribution terms with the vendor before a public or commercial firmware release.

The desktop RTL-SDR Blog driver, Tab5 SDR, OrcSDR, John-ODell P4 SDR, r4d10n P4 RTL-TCP, OpenWebRX and SDR++ were consulted as references. KSDR does not include their application code. ESP-DSP remains a candidate for later profiling. ESP-Hosted 2.12.9 and esp_wifi_remote 1.6.1 provide the C5 transport in 0.2.0. Their Apache-2.0 notices and the transitive package versions are included with the project.

- [esp-rtl-sdr source at the pinned commit](https://github.com/hardcoreerik/esp-rtl-sdr/tree/31a159df4f006a837d5041029bc6d1bc63520234)
- [LVGL v9.5.0](https://github.com/lvgl/lvgl/tree/v9.5.0)
- [ESP-IDF v5.5.5](https://github.com/espressif/esp-idf/tree/v5.5.5)


## Digital decoder addition in 0.2.2

KSDR includes the DSDcc C++ core at commit `f27b32d2df131ae3a376fe72d3fb880ae1f9ede1`, retaining its original GPL notices. See the vendored source headers and `components/dsdcc/COPYING`. The firmware uses its frame and signalling decoders without mbelib or SerialDV. Local modifications add P25 Phase 1 NID checking, implement the D-STAR header's interleaver and PRBS algorithm without the upstream GPL-2.0-only descramble compilation unit, and verify the D-STAR header CRC. Additional changes address ESP-IDF formatting, uninitialized-variable diagnostics, exception-free builds and hot-path debug output.

## Digital decoder additions in 0.2.3

- LoraRX is derived from dxlAPRS commit `10bec72314d8fbefc3316054bf737e0bfc06e3fa` under GPL-2.0-or-later, used under its GPLv3 option. The port replaces POSIX, file and socket I/O with an in-memory receiver and packet interface. The notice and license are in `components/lorarx`.
- The P25 IMBE interleave schedule comes from DSD commit `59423fa46be8b41ef0bd2f3d2b45590600be29f0` under ISC. The notice is in `components/dsdcc/p25_voice.cpp`.
- The opt-in build was compiled using upstream mbelib commit `9a04ed5c78176a9965f3d43f7aa1b1f5330e771f`. The optional source uses ISC and contains a separate patent notice. The standard image and project archive omit mbelib.
- LoRaWAN AES and CMAC use the Mbed TLS dependency resolved by ESP-IDF.

## DMR symbol recovery in 0.4.6

The DMR front end adapts the wide RRC coefficients and variance-based symbol timing approach from Jakob Ketterl’s Digiham at commit `410853cf284809b0bd2f02f56d80bd7909bd8f74`. The GPL-3.0 notice is in `licenses/digiham--LICENSE`. The embedded adaptation uses a symmetric FIR and bounded sample history, then hands dibits to the existing DSDcc decoder. The optional mbelib build synthesizes voice locally. [Pinned Digiham source](https://github.com/jketterl/digiham/tree/410853cf284809b0bd2f02f56d80bd7909bd8f74)

## Voice release and RSP1

The 0.5.9-voice checkout includes the pinned mbelib sources in [mbelib](../mbelib), including the ISC copyright and patent notice. The voice build opts in explicitly. See [Mirics adaptation and source revisions](../licenses/Mirics.md) for the MSi2500 and MSi001 integration. The current driver uses 252-pair blocks with 14-bit samples.
