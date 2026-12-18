# KSDR · KSDIY Software Defined Radio

**A receive-only touchscreen radio for the KSDIY ESP32-P4C5.** Connect a USB receiver and an antenna to tune, view the spectrum and waterfall, and listen through the onboard speaker. The ESP32-P4 performs the DSP locally. Wi-Fi is optional.

Developed by **9W2RAR** (formerly **9W3SPY**) · **BSVV Team**

[Download ksdr.bin](https://github.com/lim3soft/KSDR/releases/download/v0.5.9-voice/ksdr.bin) · [Release and checksums](https://github.com/lim3soft/KSDR/releases/tag/v0.5.9-voice) · [Operating guide](docs/receiver-workflows.md) · [Changelog](CHANGELOG.md)

![Landscape receiver showing WFM, the live-style spectrum, waterfall and tuning controls in simulation](docs/screenshots/01-receiver-landscape.png)

*Screenshots were rendered from the 0.5.9-voice LVGL interface using simulated inputs. They illustrate controls and layouts. See the [build report](release/0.5.9-voice/BUILD.md) for test coverage.*

## Get on the air

1. On a board running **BSVV Launcher**, install **ksdr.bin** through **App Library**. Check **Settings → About** for version 0.5.9-voice. Use the standalone ZIP only for a dedicated board. Its partition layout can overwrite the launcher.
2. Attach an antenna and connect the receiver to the high-speed USB-A host port. The board’s continuous USB current capacity is unverified. If USB disconnects recur, try an externally powered high-speed hub that prevents backfeeding.
3. Tap the frequency display to enter a known local station. For FM broadcasting choose **WFM**, 190 kHz bandwidth, 1.024 MSPS and SQL −100. Use **NFM** for an active narrowband analogue channel. **Use WFM** keeps the exact frequency. **Mode** also offers a rounded frequency preview.
4. Tap the USB indicator for diagnostics. Without hardware, choose **Settings → Simulate** to explore the display. Choose **Live RF** to resume reception.

## Receiver support

| Hardware | Status |
|---|---|
| KSDIY 4.3-inch ESP32-P4C5 | 480 × 800 touchscreen, landscape and portrait, onboard audio and microSD. Target P4 revision 3.1 or newer, 16 MiB flash and hex PSRAM. |
| RTL-SDR Blog V4 / V4L | Native USB driver with separate R828D and R828S profiles. |
| SDRplay RSP1-compatible 1df7:2500 | Experimental bulk USB path. Sample delivery observed. Reliable analogue FM reception remains unconfirmed. RSP1A and RSP1B are unsupported. |

## Explore the touchscreen

| Demodulation | Digital radio |
|---|---|
| ![WFM, NFM, AM, USB, LSB, CW and DSB controls](docs/screenshots/Mode.png) | ![Digital decoder and DMR slot controls](docs/screenshots/Digital.png) |
| **Recording and replay** | **Receiver settings** |
| ![WAV and raw IQ recording](docs/screenshots/REC.png) | ![Sample rate, FFT and display settings](docs/screenshots/Settings.png) |
| **Band presets** | **About KSDR** |
| ![Receive band presets](docs/screenshots/Band.png) | ![KSDR identity and acknowledgements](docs/screenshots/About.png) |

<details>
<summary>Portrait receiver</summary>

<img src="docs/screenshots/02-receiver-portrait.png" width="360" alt="KSDR portrait receiver with simulated spectrum and waterfall">

Choose **Settings → Display** to change orientation and restart.
</details>

- **Mem and Scan** support 48 saved channels, favourites, CSV import and export, continuous scanning and swept panorama.
- **REC** saves WAV or unsigned CU8 I/Q to microSD. Replay recordings through the local receiver.
- **Digital** includes APRS, DMR, NXDN 4800/9600, YSF, D-STAR, P25 Phase 1 and LoRa monitoring. The voice build supports selected unencrypted formats. Read the [decoder limits and validation notes](docs/digital.md).
- **Portal** provides optional HTTPS monitoring, audio and tuning. Change the initial password on first login. Enable unauthenticated RTL-TCP only on a trusted LAN. An active client takes exclusive control until disconnected or reclaimed locally. See the [network and storage guide](docs/receiver-workflows.md).

## Build from source

Activate [ESP-IDF v5.5.5](https://github.com/espressif/esp-idf/tree/v5.5.5) with the ESP32-P4 toolchain. Run from the repository root. Component Manager downloads dependencies on first build.

```sh
./tools/build-local-voice.sh ./mbelib
# Launcher image in build-voice/ksdr.bin
```

For a build without the optional voice codec, use a separate build directory.

```sh
idf.py -B build -D IDF_TARGET=esp32p4 build
```

### Host checks

```sh
sh tests/run.sh
sh tests/run_mode_return.sh
sh tests/run_rsp1.sh
sh tests/run_digital.sh
node tests/portal_session.cjs
```

To reproduce the screenshots after resolving the managed components, run the following from the repository root. The host renderer writes PPM images.

```sh
cmake -S tests/ui_snapshot -B build-gallery
cmake --build build-gallery -j4
mkdir -p build-gallery/images
KSDR_GALLERY=1 build-gallery/ksdr_ui_snapshot build-gallery/images landscape
KSDR_GALLERY=1 build-gallery/ksdr_ui_snapshot build-gallery/images portrait
```

## Documentation and licences

[Architecture](docs/architecture.md) · [Hardware checks](docs/acceptance.md) · [Known issues](docs/progress.md) · [Third-party components](docs/third-party.md)

KSDR application code uses [AGPL-3.0-only](LICENSE). Third-party components retain their own licences. Review the [Mirics source notes](licenses/Mirics.md), [mbelib copyright](mbelib/COPYRIGHT) and [patent notice](mbelib/README.md) before redistribution.
