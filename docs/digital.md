# Digital radio in KSDR 0.5.2

Open **Digital** on the receiver toolbar, tune to the signal and select a decoder. KSDR processes the signal on the ESP32-P4. APRS retains analogue audio. The standard image displays digital voice signalling and mutes raw discriminator audio.

| Mode | Standard image | Optional voice build |
|---|---|---|
| APRS | Bell 202 1200-baud AFSK and FCS-checked AX.25 UI packets | Same |
| DMR | Slot type, colour code and supported unit IDs | Unencrypted AMBE, host-tested with discriminator audio |
| P25 Phase 1 | BCH-checked NAC and DUID | Clear IMBE after validated LDU2 encryption signalling, host-tested with discriminator audio |
| NXDN 4800/9600 | Supported RAN, message type and unit IDs | Unencrypted half-rate AMBE, host-tested with an NXDN96 discriminator recording. |
| YSF / C4FM | FICH and supported callsign or routing metadata | Voice through DSDcc, host-tested with recorded YSF voice/data frames |
| D-STAR | Radio header callsigns and supported slow-data text | AMBE speech, host-tested with discriminator and I/Q replay |
| LoRa | CRC-checked physical packets and keyed LoRaWAN 1.0.x data payloads | Same |

In **Digital**, select **DMR**. KSDR displays voice-burst activity and signalling for both slots while you tune DMR channels. The **DMR audio slot** picker is independent of those indicators. In an optional voice build, **Auto** follows an active clear call, while **Slot 1** and **Slot 2** restrict speaker audio to that slot. A VOICE indication reports a detected voice burst and can appear on protected calls or on a build without a codec.
P25 Phase 2, trunk following, protected digital voice decryption, and full-rate NXDN speech are unavailable. C4FM is a modulation used by multiple protocols.

## LoRa channels

Tune to the channel or start of an eight-channel sweep. Open **Digital → LoRa channels**, choose SF7–SF12, 125/250/500 kHz and normal or inverted I/Q, then start **Monitor** or **Scan 8 channels**. A chirp indication marks a candidate. A packet indication requires successful PHY decoding and CRC. The sweep steps one bandwidth at a time and pauses for active frames. Spreading factor and bandwidth are set manually.

For a LoRaWAN 1.0.x session you operate, select **LoRaWAN keys**. Enter the 16-byte AppSKey and NwkSKey as 32 hexadecimal characters each, plus the high 16 bits of the session frame counter. KSDR verifies the MIC before displaying plaintext. Reload the high bits when they change. Keys stay in RAM and clear on restart. Use **Clear keys** to clear them immediately. The monitor does not derive session keys or handle join requests, LoRaWAN 1.1, Meshtastic or MeshCore encryption.

Host tests recovered raw LoRa and LoRaWAN packets from independently generated 1.024 MSPS unsigned I/Q, recovered LoRaWAN plaintext and rejected a corrupt MIC and wrong frame counter. The screenshot gallery uses host fixtures. Live RF performance is unmeasured.

## Optional voice build

The standard firmware omits the vocoder. An integrator who has verified the applicable codec distribution rights can build with an external mbelib source checkout. The adapter was compiled with upstream commit `9a04ed5c78176a9965f3d43f7aa1b1f5330e771f`.

```sh
./tools/build-local-voice.sh /absolute/path/to/mbelib
```

The script produces a launcher app image at `build-voice/ksdr.bin`. About identifies it as `0.5.2-voice`. Once installed, it decodes on the board without any external service.

Clear voice PCM enters the same 48 kHz path as analogue audio. The generated PCM was checked on the host with DMR, half-rate NXDN96, P25 Phase 1 and YSF recordings. ESP32-P4 speaker operation, realtime load and intelligibility on the board still need validation.

Run `tests/run_digital.sh` for generated LoRa, APRS and P25 regressions. Its optional PCM arguments use signed 16-bit little-endian 48 kHz mono in the order DMR, D-STAR, YSF, NXDN96, P25 and NXDN96 for the half-rate clock fixture.

- [OpenWebRX+ release history](https://github.com/0xAF/openwebrxplus/blob/master/debian/changelog)
- [DSDcc validation recordings](https://github.com/f4exb/dsdcc/tree/f27b32d2df131ae3a376fe72d3fb880ae1f9ede1)
- [DSD-samples recordings](https://github.com/szechyjs/dsd-samples/tree/33170291d7d5185c73e06c3eb440513791c237b1)

## DMR recovery in 0.4.6

The flat 48 kHz FM discriminator feeds an 81-tap wide RRC filter and a dedicated clock that adjusts the ten-sample symbol window using phase variance. Adaptive 4FSK thresholds produce dibits for DSDcc. DSDcc validates embedded privacy signalling and the voice build uses local mbelib synthesis. [OpenWebRX DMR signal chain](https://github.com/jketterl/openwebrx/blob/develop/csdr/chain/digiham.py)

On the 54.352-second 256 kSPS user capture, explicit Slot 2 produced 127,680 PCM samples compared with 104,640 in 0.4.5. This is 2.66 seconds of intermittent audio. The replay contains repeated exact repeater data syncs only about 211 symbols apart. The ordinary same-slot cadence is 288 symbols. An 8 KiB I/Q block at 256 kSPS spans 76.8 symbols, which is consistent with missing samples. The capture alone cannot establish where samples were lost. Live validation should correlate speaker output and clear PCM with changes in `drop_pairs`, `overrun` and `usb_err` during a known-clear call.

## DMR audio timing in 0.4.7

The decoder waits for the current burst’s embedded privacy field before sending its first 20 ms voice frame to the vocoder. The speaker can wait up to 40 ms for more DMR PCM after a gap. This can smooth burst delivery and adds startup latency. A missing I/Q block still leaves a hole in the signal. The serial log reports `dsp_in` as the interval average of I/Q pairs read by the receiver, alongside USB `actual`, `drop_pairs`, `pcm_gaps`, `pcm_drop` and `i2s_err`. Collect consecutive lines during a known-clear live call to compare the stages.

## Measuring DMR performance in 0.4.8

Use the launcher image and listen to a known-clear call for at least 15 seconds. The receiver logs `ksdr_rx` and `ksdr_dmr` every five seconds during live DMR. A single active slot requires 50 voice frames per second, arriving in groups of three per 60 ms. `codec_mean_us` and `codec_peak_us` measure the elapsed duration of a single frame's FEC, AMBE synthesis and PCM conversion. `codec_frames` counts work across both slots, including when only one slot is selected for listening. Zero frames means there is no codec timing result for that interval.

`rx_work_pct` compares elapsed channel DSP, DMR decoding and PCM extraction to the I/Q duration processed. It excludes USB waiting, recording, spectrum, network and speaker output. A value near 100 means little time remains for those other stages. `blocks_over_budget` counts individual blocks whose processing exceeded their I/Q duration. Individual overruns can be absorbed by buffering. Check sustained load and compare `dsp_in`, `drop_pairs`, `pcm_drop` and `i2s_err` with consecutive log lines.

## DMR synthesis optimization in 0.4.9

The live 0.4.8 measurements at 256 kSPS showed 57–83 ms average codec time per frame, with peaks up to 127 ms. The vocoder gets a 20 ms per-frame budget on average for one active slot, with DSP and playback overhead sharing the receiver's available time. During sustained overload the dongle continued delivering about 256 kSPS, while receiver consumption fell as low as 129 kSPS. The logs consistently reported zero I2S errors.

The 0.4.9 build uses a linearly interpolated cosine lookup inside mbelib’s synthesis source. Hardware fused arithmetic reduces the accumulated phase accurately on ESP32-P4. Large and non-finite inputs use the standard cosine implementation. With an explicit slot selection, the vocoder synthesizes only that slot. Both slots’ signalling remains available. The existing `codec_mean_us`, `codec_peak_us`, `rx_work_pct` and `drop_pairs` counters allow comparison on the same call after updating.

## DMR playback in 0.5.0

The 0.4.9 board logs held `drop_pairs` at zero and measured 10–14 ms typical codec time per 20 ms frame. The clean-call frame rate was still consistent with one missing 60 ms burst per 360 ms superframe. The first burst carries a sync word in place of embedded signalling. KSDR now holds its three codec frames per slot and releases them only after valid clear signalling at the expected position in the next burst on that slot. The later burst must mark the start of embedded link control. Protected or unconfirmed bursts remain muted. [ETSI DMR air interface, TS 102 361-1](https://www.etsi.org/deliver/etsi_ts/102300_102399/10236101/02.07.01_60/ts_10236101v020701p.pdf)

The PSRAM-backed speaker queue holds up to 300 ms of PCM and allows up to 100 ms prefill after a gap. The DMR speech path applies a 300 Hz high-pass filter before automatic gain adjustment. Simpler spectral gain math offsets some of the cost of recovering the missing audio. A recovered burst adds a short delay while the decoder waits for confirmation. The adjusted queue and speaker sound need a KSDIY check.

## NXDN 4800 and 9600 in 0.5.1

Tune a conventional channel or a known traffic frequency and select **Digital → NXDN 4800** for 6.25 kHz channels or **NXDN 9600** for 12.5 kHz channels. Use 256 kSPS for the initial live test. Both rates now use a flat FM discriminator independent of analogue squelch and matched 4FSK symbol recovery. The narrow mode uses a 2,400 symbol/s clock and the wider mode uses 4,800 symbols/s. The receiver also normalizes inverted signals and checks call signalling before playing clear AMBE EHR voice. The NXDN PCM counter increases when the decoder sends voice to playback. NXDN96 EFR calls provide signalling only with this codec. Trunk following is unavailable. [ITU-R NXDN air interface and vocoder modes](https://www.itu.int/dms_pub/itu-r/opb/rep/R-REP-M.2014-3-2016-PDF-E.pdf#page=98)

Serial output includes `ksdr_nxdn` with the selected bit rate and cumulative clear PCM samples. If reception is silent, check the RAN and call status and capture consecutive `ksdr_nxdn` and `ksdr_rx` lines during a clear call. 

## P25 Phase 1, YSF and D-STAR in 0.5.2

At 256 kSPS tune a known voice channel and select **Digital → P25 Phase 1**, **YSF / C4FM** or **D-STAR**. All three modes use the flat FM discriminator before analogue squelch. YSF also uses matched 4FSK timing recovery. D-STAR uses the built-in AMBE voice codec. P25 voice requires validated clear encryption signalling. YSF validation used a voice/data recording and covers that fixture's framing. **Voice PCM** in the Digital menu and `ksdr_voice` in the serial log show samples produced for playback.
