# KSDIY board acceptance

Use a board labelled KSDIY ESP32-P4C5, 4.3-inch ST7102/ST7123, P4 rev 3.2, with its speaker connected. Attach the Blog V4 antenna before testing FM. Connect a computer to **USB-TTL** for logs and use **HS-USB Type-A** for the dongle or its high-speed powered hub. Check the silk labels on the PCB revision in hand.

## Install and collect logs

Prefer the existing BSVV App Library and the app-only firmware from this build. For the optional standalone install, use a dedicated board or explicitly choose to replace the current P4 firmware and partition table. Preserve a private 16 MiB flash backup before replacing existing firmware. KSDR uses the P4 and requires no C5 firmware update.

Generated standalone offsets and flashing arguments are in `build/flasher_args.json`. From the project root after activating the toolchain and substituting the serial port:

```sh
python -m serial.tools.list_ports -v
idf.py -p /dev/ttyUSB0 flash
```

The command above writes the second-stage bootloader, KSDR partition table and factory application. For board testing without flashing, open the existing serial port and record the serial console at 115200 baud:

```sh
idf.py -p /dev/ttyUSB0 monitor
```

On Linux use `script -q ksdr-session.log` before running the monitor if saving the entire terminal transcript. Start capture before booting KSDR. Send the boot log, a screenshot of **Settings → Diagnostics**, the tested frequency and sample rate, and a description of audible or visible behavior. The firmware logs a `ksdr_rx` snapshot every five seconds during live reception.

## Acceptance sequence

| Check | Actions and evidence |
|---|---|
| Boot with no dongle | Use the touchscreen, open the keypad, change mode and open diagnostics. Record boot, panel orientation, correct touch coordinates and USB wait state. |
| Simulated signal | Select **Simulate**. Choose WFM, open squelch and set volume to 30%. Expect a repeating tone with scrolling spectrum and waterfall. Verify **SIMULATION** is visible. |
| Detect Blog V4 | Select **Live RF**. Insert the dongle on HS-USB. Confirm **LIVE RF** and record the product, VID/PID and high-speed indication, plus the R828D/V4 startup log. |
| Receive FM | Use the keypad to enter a strong local FM station. Confirm the expected station is audible on the board’s speaker at 1.024 MSPS. Check that touching a visible station moves the dial and traces. |
| Controls | Change squelch, mute, volume, gain, bandwidth and mode. Try a known AM or narrowband signal if available. Listen for clipping, unwanted transients and long audio gaps. |
| Recall and persistence | Save one preset, tune away, recall it, then tune again and wait three seconds before restarting. Confirm the last settings and saved preset. If using BSVV, relaunch KSDR and verify the launcher’s other apps remain available. |
| Recovery | While receiving, unplug the receiver. Check that the interface stays responsive. Reconnect it, allow several seconds for enumeration, and verify reception resumes. Test a powered hub separately if direct connection is unreliable. |
| Offline | Keep the KSDR receiver open with no browser or network connection. Verify all local reception controls and audio continue to work. |
| Sustained reception | Run for 30 minutes at 1.024 MSPS and FFT 2048, then run a multi-hour test if practical. Record starting and ending counters, average actual sample rate, UI responsiveness, resets, and any audible interruptions. |
| Other rates | Repeat with each configured rate once the baseline passes. Check for overrun growth and record the longest clean interval at each setting. |

A loss-free baseline requires stable audio and zero observed I/Q losses. USB bulk starvation counters count blocks, so they are considered independently of the byte-based dropped-pair counter. PCM queue starvation is a software estimate of output starvation and needs comparison with what is audible. Use serial measurements and screenshots as evidence rather than interpreting a stable-looking waterfall as proof of uninterrupted sampling.

## Troubleshooting

- **USB WAIT** · Confirm the board’s HS-USB host connector, enable the powered hub if present and reseat the receiver. Try **Retry USB**. Capture USB errors and power-source details.
- **Repeated USB resets** · Try a correctly powered USB 2.0 high-speed hub and compare the log. Direct-connection reliability depends on VBUS capacity and supply quality. The firmware cannot measure the dongle’s current draw.
- **Spectrum but no sound** · Lower squelch to −100, unmute, select the correct mode and check the physical speaker connection. If simulation also has no sound, capture ES8311/I2S initialization logs.
- **Drop counters increase** · Return to 1.024 MSPS with FFT 2048 or 1024 and run the same test again. Report the settings and whether the drop counters increase while the audio remains intelligible.

## Digital receiver checks for 0.2.3

1. Use a LoRa transmitter you control to send a CRC-enabled test payload. Match the receiver's frequency, spreading factor, bandwidth and I/Q polarity. Confirm that the packet counter increases and the expected bytes are shown. Repeat at 1.024 MSPS.
2. For an active LoRaWAN 1.0.x session you operate, enter both session keys and the current high 16 bits of the frame counter. Send a known payload and verify the displayed plaintext. With an incorrect network key, verify that plaintext is absent. Clear keys and make sure plaintext no longer appears.
3. On the optional voice build, use a clear DMR, NXDN half-rate or P25 Phase 1 test signal. Verify the decoded protocol, listen on the onboard speaker, and watch the diagnostic counters for I/Q drops and audio underruns. Check that protected test traffic stays muted.
4. Repeat with Wi-Fi disabled. Record the firmware version, input frequency, sample rate, elapsed time and diagnostic counts. Delete any logs that contain private test payloads before sharing.
