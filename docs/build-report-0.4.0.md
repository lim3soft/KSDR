# KSDR 0.4.0 digital voice build

A single local ESP32-P4 build can link the external MBE codec for DMR, half-rate NXDN, P25 Phase 1 and YSF. YSF speech now reaches the same PCM output used by the other voice modes. The YSF decoder discards frames whose frame information channel fails Golay or CRC checks.

The optional image is labelled 0.4.0-voice in About. Its codec was linked from mbelib commit 9a04ed5c78176a9965f3d43f7aa1b1f5330e771f. The firmware and source archive distributed in the standard release omit the codec. Its upstream notice leaves patent and redistribution rights to be verified for the intended use. Build instructions are in DIGITAL.md.

Host discriminator recordings produced 699,840 DMR, 207,360 half-rate NXDN96, 259,200 P25 Phase 1 and 1,545,600 YSF 48 kHz PCM samples. These are decoder-output checks. They do not measure intelligibility or speaker playback on the KSDIY. NXDN full-rate and P25 Phase 2 speech are unavailable. Results do not validate every YSF voice framing variant.
