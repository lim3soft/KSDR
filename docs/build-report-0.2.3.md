# KSDR 0.2.3 build and validation

Built for ESP32-P4 using the pinned ESP-IDF 5.5.5 toolchain, KSDIY BSP 1.3.2 and the project's `sdkconfig.v020`. The standard image uses the existing launcher-compatible app partition. Bootloader and partition images are supplied separately for dedicated-board flashing. Use **App Library** to upload only `ksdr.bin` on a board with the launcher.

| Host verification | Result |
|---|---|
| Generated analogue DSP and FFT regression | Passed |
| Generated APRS FCS, P25 NID and LoRa chirp regression | Passed |
| Independent LoRa PHY and LoRaWAN fixtures at 1.024 MSPS | Recovered 17-byte raw LoRa payload and authenticated LoRaWAN plaintext |
| LoRaWAN invalid MIC and wrong high counter | Both rejected |
| Opt-in DMR voice fixture | 699,840 PCM samples at 48 kHz |
| Opt-in P25 Phase 1 voice fixture | 259,200 PCM samples at 48 kHz |
| Opt-in NXDN96 half-rate voice fixture | 207,360 PCM samples at 48 kHz |
| Host LVGL capture | About, Wi-Fi, LoRa, LoRaWAN key entry and other implemented pages rendered with fixtures |

See the build and test logs for output and the image verification report for the binary checksum. The generated flash arguments apply to a dedicated standalone board. Only use them with explicit authorization to replace that board's firmware and partition layout.

No KSDIY board was connected for validation. Dongle reception, LoRa sensitivity, display rotation, onboard speaker audio, microSD throughput and sustained DSP performance remain hardware acceptance items. See `docs/acceptance.md` for board tests. The optional voice tests verify PCM production from discriminator recordings, so real RF robustness and speech playback with the onboard codec still need testing.
