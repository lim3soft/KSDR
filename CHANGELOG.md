# Changelog

## 0.5.9

- Restore the previous analogue mode and bandwidth after digital decoding. Save the analogue settings while decoding. Add a direct Use WFM control and DSP configuration logging.

## 0.5.8

- Added an optional FM broadcast preset with a frequency preview, analogue FM DC removal and a speaker PCM peak in Diagnostics.

## 0.5.7

- Explicit analogue selection releases digital and LoRa monitoring. RSP1 now uses 252-pair 14-bit USB blocks with adaptive conversion to CU8.

## 0.5.6

- Added RSP1 RF route selection, a synthesizer wake delay and I/Q level logging.

## 0.5.5

- Added experimental native MSi2500 bulk RX and MSi001 tuning for RSP1-compatible hardware. Added simulated USB-frame to WFM tests.

## 0.5.4

- Move TLS allocations to PSRAM, increase HTTPS stack headroom and separate the WebSocket credential.
- Identify RSP1-compatible USB hardware without streaming. Show V4L explicitly.
- Return to BSVV Launcher from Settings after SD cleanup.

## 0.5.3

- Added a 48-entry channel library, favourites and saved-channel scanning with SD CSV import and export.
- Added SD recording browsing, WAV and CU8 playback, 30-second I/Q clips and SigMF metadata.
- Added decoder sync diagnostics and an explicit tap-to-tune swept panorama.
- Added WebSDR mode and bandwidth controls, authenticated WebSocket data with HTTP fallback, and an opt-in exclusive LAN RTL-TCP server.

## 0.5.2

- Enabled D-STAR AMBE voice in the launcher voice build.
- Routed P25 Phase 1, YSF and D-STAR through the flat discriminator, bypassing analogue squelch for digital decoding.
- Applied matched 4FSK recovery to YSF and added voice PCM diagnostics for all three modes.

## 0.5.1

- Added flat discriminator input and matched 4FSK symbol recovery for NXDN 4800 and 9600.
- Added NXDN EHR voice output diagnostics and identified EFR calls in the receiver UI.

## 0.5.0

- Recovered DMR sync-burst audio after validating the following burst on the same slot.
- Increased speaker queue capacity and enabled a DMR speech high-pass filter before gain adjustment.

## 0.4.9

- Accelerated MBE cosine synthesis with a bounded interpolated lookup and hardware fused arithmetic on ESP32-P4.
- Skipped audio synthesis for the unselected DMR slot while continuing to decode its signalling.

## 0.4.8

- Added per-frame DMR codec timings and receiver processing budget counters during live reception.

## 0.4.7

- Buffered the first DMR voice frame until the current burst confirms it is clear.
- Added a bounded speaker prefill after DMR audio gaps and logged the sustained I/Q rate delivered to the receiver task.

## 0.4.6

- Added wide root-raised-cosine filtering and a DMR-specific 4FSK symbol clock based on the OpenWebRX Digiham signal chain.
- Validated Slot 2 voice recovery with the provided CU8 capture and an FM-modulated reference fixture.

## 0.4.5

- Reduced the DMR matched filter’s memory traffic and cached the symbol timing filter coefficient.
- Fixed timing detector overflow and raised the DMR discriminator level with saturation.

## 0.4.4

- Matched the launcher SD bus settings, added a DMA-aligned staging buffer and reported the exact recording failure stage.

## 0.4.3

- Added a 256 kSPS sample rate for narrow channels and reset decoder state after a stream-rate change.

## 0.4.2

- Reduced DMR channel filtering and display workload and added I2S speaker sample and peak logs.

## 0.4.1

- Show DMR embedded privacy signalling per slot alongside decoded PCM duration.

## 0.4.0

- Added YSF voice playback to the same local codec build as DMR, NXDN and P25 Phase 1.
- Marked codec-enabled builds with a voice version suffix and added a local build command.

## 0.3.9

- Feed DMR from the flat FM discriminator independently of analogue squelch.
- Show whether the DMR vocoder is absent or how much clear PCM it has produced.

## 0.3.8

- Show DMR voice-burst activity on both slots independently of the speaker slot selection.

## 0.3.7

- Added display-only sleep and wake using the board power key.
- Added a one-tap sweep stop and independent receiver stop and resume.

## 0.3.6

- Added continuous stepping to Auto Scan and LoRa Sweep.
- Added DMR time-slot selection for metadata and optional clear voice.
- Increased HTTPS task stack margin and added login and reset diagnostics.

## 0.3.5

- Reduced internal USB I/Q DMA payload from 96 KiB to 32 KiB and removed the unused callback ring in read-only mode.
- Added allocation-stage logs and a touchscreen DMA memory diagnostic.

## 0.3.4

- Enabled live I/Q startup for the RTL-SDR Blog V4 Lite R828S driver profile.

## 0.3.3

- Added USB host and RTL candidate counts and a physical USB-A power cycle to manual retry.

## 0.3.2

- Auto Scan reports the actual blocker and takes over from LoRa only when the user starts a valid scan.

## 0.3.1

- Added an RTL-SDR connection button and a configurable live frequency-range scanner.

## 0.3.0

- Added authenticated WebSDR frequency tuning with a touchscreen Monitor only control.
- Synchronized the web dial with the receiver frequency and added a tuning indicator.

## 0.2.9

- Replace the local portal CA and HTTPS certificate when the active IP address changes.

## 0.2.8

- Issue an HTTPS certificate for the active IP address from a persistent per-device local CA.
- Export the public CA certificate over the serial console at portal startup.

## 0.2.7

- Wait for Hosted station startup and use asynchronous C5 scans with the result count from ScanDone.

## 0.2.6

- Use default C5 scan timings, bound Hosted scan results and report the exact failing scan stage.
- Try saved profiles omitted from the bounded scan after visible profiles.

## 0.2.5

- Restored LVGL keyboard icons in Wi-Fi setup and LoRaWAN key entry with the original keyboard layout.

## 0.2.4

- Fixed station retry ordering and report distinct C5, scan, station, hotspot and HTTPS errors.
- Retry a failed Wi-Fi start while Wi-Fi is enabled.

## 0.2.3

- Added native CRC-checked LoRa packet decoding and LoRaWAN 1.0.x session-key decryption.
- Added a separate opt-in build for clear DMR, half-rate NXDN and P25 Phase 1 voice with an external vocoder.

## 0.2.2

- Added the native Digital page with APRS packet decoding and DMR, NXDN, YSF/C4FM, D-STAR and P25 Phase 1 signalling metadata.
- Added an experimental LoRa chirp monitor and eight-channel sweep.
- Verified the decoder paths with generated test signals and recorded discriminator audio. Updated the About, Wi-Fi and digital screenshots.

## 0.2.1

- Added touchscreen Wi-Fi scanning, signal strength and security indicators, and direct saved-profile selection.
- Save up to six successfully connected profiles and retry known networks at boot.
- Persist Wi-Fi and portal preferences separately. Wi-Fi can stay connected with WebSDR disabled.

## 0.2.0

- Added explicit Portrait and Landscape choices and an About menu with the KSDR waveform logo and BSVV Team credit.
- Added bounded asynchronous WAV and raw I/Q recording to microSD.
- Added an opt-in HTTPS WebSDR monitor using the DHCP-assigned LAN IP or a fallback WPA2 hotspot, with mandatory first-login password change.
- Captured native LVGL and browser screens with simulated receiver data.

## 0.1.0

- Added a native ESP32-P4 receiver for KSDIY with app-only and standalone builds.
- Integrated the Blog V4 ESP USB host driver, retryable acquisition and stream diagnostics.
- Added CU8 input, FFT, analogue demodulation, PCM, labeled simulation and native LVGL controls.
- Added a debounced NVS settings schema and one quick memory.
- Recorded generated-I/Q test results and prepared the board acceptance checklist.
