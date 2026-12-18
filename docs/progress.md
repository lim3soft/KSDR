# Development progress and known issues

| Scope | Implemented | Compiled | Simulated or host-checked | KSDR hardware-tested |
|---|---|---|---|---|
| Board baseline, LVGL and manual orientation | Yes | Yes | App image structure | Pending |
| Native USB host and Blog V4 profile, HF path, bounded I/Q | Yes, upstream driver integration | Yes | Upstream host policy/profile tests | Pending |
| Detach/reconnect, retries, USB diagnostics | Yes | Yes | Driver policy checks | Pending |
| FFT 512–4096, four windows, waterfall, palettes, zoom | Yes | Yes | Generated complex tone at FFT 2048 | Pending |
| WFM, NFM, AM, USB, LSB, CW and DSB | Yes | Yes | Generated checks for mandatory six modes | Pending |
| 48 kHz PCM, software volume and squelch, ES8311 output | Yes | Yes | PCM generation and resampling at all five configured input rates | Pending |
| Touch tuning, band presets, bandwidth, quick memory and debounced NVS | Yes | Yes | Image structure | Pending |
| BSVV app-only integration | App package prepared | Yes | Offline image verification | Pending |
| 960 kSPS through 2.4 MSPS RF throughput | Options available | Yes | DSP resampling only | Pending for every rate |
| SD WAV and raw CU8 recording | Yes | Yes | LVGL recording workflow | Pending actual card writes and throughput |
| Editable bands, full memory database, scanner, recording playback | Not implemented | — | — | — |
| C5 station / WPA2 AP, HTTPS WebSDR monitor and first-login password change | Yes | Yes | Browser workflow with simulated endpoints | Pending |
| Remote tuning, WebSocket transport and RTL-TCP | Not implemented | — | — | — |
| APRS and digital signalling metadata | APRS, DMR, NXDN, YSF/C4FM, D-STAR, P25 Phase 1 NID | Yes | Generated and captured discriminator audio | Pending |
| LoRa chirp monitor and sweep | Yes, candidate detection | Yes | Generated I/Q | Pending |
| LoRa PHY packets and keyed LoRaWAN 1.0.x data | Yes | Yes | Independently generated RTL-rate I/Q | Pending |
| Clear DMR, half-rate NXDN and P25 Phase 1 voice | Optional codec build | Yes | Recorded discriminator audio to PCM | Pending |
| RDS, ADS-B decoder, digital voice, LoRa payload and LoRaWAN decryption | Not implemented | — | — | — |

## 0.5.3 receiver workflows

The channel library and favourites scanner, SD recording browser and WAV/CU8 replay, panorama, authenticated WebSocket data and exclusive RTL-TCP are implemented and compiled. See [the operating guide](receiver-workflows.md) and [the release build report](../release/0.5.3-voice/BUILD.md) for host verification and pending hardware checks. Recent user tests confirmed live DMR and NXDN voice. The original baseline table above records the earlier bring-up state.

## Known issues

- No accessible KSDIY board or dongle was available. Presence, direct USB power margin, hotplug, live HF/VHF/UHF tuning, touchscreen mapping, codec output and app settings persistence remain open.
- The portable CIC/FIR path needs P4 profiling and real RF validation. Narrow-filter selectivity, adjacent-channel rejection and wideband FM response have yet to be measured. WFM currently uses mono with fixed 50 µs de-emphasis. CW pitch is fixed at 700 Hz.
- WebSDR uses authenticated HTTPS polling and is monitor-only. The SD workflow needs throughput and removal testing with real hardware. The ADS-B band preset sets an RF frequency only.
- There is one quick memory. Presets are fixed in this build. Advanced touch gestures, adjustable PPM through the UI, settings import/export, full reset, adaptive workload profiling and calibrated power readings are pending.
- The KSDIY BSP manages display recovery. Initialization and 90°/0° orientations must be checked on the board. Waterfall and spectrum refresh are best effort.
- The open driver carries a USB enumeration fault guard. Its documented upstream hardware observations apply only to the tested targets, USB topologies and versions. Use board logs before tuning retry limits or selecting a different driver.
- The shared ChatGPT URL could not be opened from the development environment. This build follows the supplied project specification.

## Roadmap

1. Close the standalone acceptance checklist and capture the sustained 1.024 MSPS baseline. Profile P4 DSP, service latency, internal/PSRAM headroom and the display path before claiming a maximum sustainable rate.
2. Extend the local receiver with multi-entry memory import/export, timed scanning, and bounded SD audio and I/Q recording.
3. Bring up the C5 using the launcher’s known SDIO wiring and preserve its existing firmware. Layer authorized WebSDR control and bounded FFT/PCM streaming on the shared receiver state.
4. Add opt-in RTL-TCP using an independent bounded raw I/Q stream. Validate backpressure, local control and interoperability before enabling concurrent sessions.
5. Integrate and validate digital modules in sequence with recorded fixtures and live data. Document measured metrics and the licensing constraints for any voice decoder.

## 0.5.4 USB and portal update

Compiled for ESP32-P4. RSP1 descriptor recognition only, V4L profile selection and browser credential selection tested on host. Launcher return, HTTPS stability and physical hotplug pending. See the [test plan](../release/0.5.4-voice/BUILD.md).

## 0.5.5 RSP1

The new native RSP1 receive path supersedes the detection-only release. Synthetic block conversion through 48 kHz WFM passed for all six rates. USB and RF acceptance remains pending. See [board tests](../release/0.5.5-voice/BUILD.md).

## 0.5.6 RSP1 input selection

The 0.5.5 field log confirms USB stream startup after repeated enumeration errors and subsequent sample delivery at about 1.02 MS/s. Station reception remains unconfirmed. See the [route comparison](../release/0.5.6-voice/BUILD.md).

## 0.5.7 RSP1 FM audio

Built for P4. All 24 generated RSP1 FM tests passed. Physical NFM and WFM audio and decoder handoff remain pending. See [board test instructions](../release/0.5.7-voice/BUILD.md).

## 0.5.8 FM reception

Preview and analogue offset tests passed. No live hardware tests here. See [FM setup](../release/0.5.8-voice/BUILD.md).

## 0.5.9 Analogue mode restoration

The supplied trace showed NFM at 102632702 Hz throughout. Host tests cover returning from digital decoding and the settings selected for persistence. See [board checks](../release/0.5.9-voice/BUILD.md).
