# Receiver workflows in 0.5.3

## Channel library and scans

Open **Mem → Save current**. A preset stores the frequency, analogue mode, digital decoder, bandwidth, step, RF gain, squelch and DMR audio slot. Give it a name and mark it as a favourite if needed. Tap a preset to tune, rename or delete it. **Use current settings** copies the current receiver settings to the selected preset while keeping its name and favourite status. The library holds 48 entries in NVS. **Recall old preset** retrieves the legacy quick memory.

Select **Scan all** or **Scan favourites**. With **Keep moving on signals** enabled, the scanner continues through active channels. Otherwise it pauses according to signal level and squelch. Use the main scan button to stop.

**Mem → SD import / export** writes `/KSDR/channels-export.csv`. Move any older export before exporting again. To import, copy or rename a compatible file to `/KSDR/channels.csv`. Import appends validated rows as one operation and rejects an invalid file or one that exceeds the remaining capacity. Reopen the library after an import. Use an exported file as a template. The mode indices are WFM 0, NFM 1, AM 2, USB 3, LSB 4, CW 5 and DSB 6. The decoder indices are Off 0, APRS 1, DMR 2, NXDN 4800 3, NXDN 9600 4, YSF 5, D-STAR 6 and P25 7. The slot values are Auto 0, Slot 1 and Slot 2.

## Recording and replay

In **REC**, choose **Audio WAV**, **Raw I/Q** or **30 s I/Q clip**. A clip stops after capturing 30 seconds' worth of samples, or earlier if storage cannot keep up. Successful I/Q captures include a separate `.sigmf-meta` file with the center frequency, sample rate and CU8 filename. Keep the two files together when using a SigMF tool. [SigMF dataset naming](https://sigmf.org/)

Open **REC → Browse / play** and select a file. The list shows up to 24 supported recordings from the card's `KSDR` folder. WAV playback supports KSDR's 48 kHz mono PCM format. For raw I/Q, the receiver reads the center frequency and sample rate from the filename. For example, copy a known 436.355 MHz, 256 kSPS capture as `436355000_256000_0001.cu8`. Select a mode or digital decoder as usual. The dial and spectrum identify the recording as **SD REPLAY**, and I/Q passes through the same demodulator and decoder as live samples. Replay stops at the end of the file or when you tap **Stop playback**. Live reception resumes at the prior tuning settings unless the receiver was stopped or settings were changed during replay.

The Digital panel shows frame sync for the generic voice modes, DMR per-slot signalling, decoded PCM and speaker queue gaps where applicable. The PCM counter reports what the decoder produced, and the gap counter is cumulative.

## Swept panorama

Enter Start and Stop frequencies under **Auto scan**, then tap **Panorama**. Panorama uses the middle of successive FFT slices, displays a stitched spectrum and marks the strongest plotted frequency. Tap the graph to tune there, then save it under **Mem** if desired. The sweep temporarily controls the tuner and requires digital monitoring and scanning to be off. Closing the panorama or completing the sweep restores the previous frequency. The maximum span is 24 times the sample rate. Measurements are in dBFS and can vary with tuner gain across slices.

## WebSDR and RTL-TCP

WebSDR retains its HTTPS login and first-login password change. It requests binary FFT and audio frames over one authenticated WebSocket and falls back to the authenticated HTTP endpoints if the socket fails. Enable **Allow web tuning** on the touchscreen to change analogue mode and bandwidth from the browser. The browser also shows the selected digital decoder and decoded voice PCM count.

Open **Portal → RTL-TCP → Enable RTL-TCP** only on a trusted Wi-Fi network. Connect the SDRoxide RTL-TCP input to the KSDR Wi-Fi IP address at port **1234**. The server accepts one client from the local IPv4 subnet and exposes raw CU8 I/Q. It handles frequency, supported sample rate, gain mode, manual gain and PPM commands. An active client temporarily uses the receiver exclusively. A stalled client is disconnected rather than allowed to accumulate samples. Tap **Disable / reclaim** to restore local operation. RTL-TCP starts disabled on every boot and uses the original protocol without credentials or encryption. Keep it on the LAN.

The new SD, panorama and remote workflows need a hardware acceptance run. The host tests cover parsers, decoding regressions, mocked browser transport and the RTL-TCP data protocol.
