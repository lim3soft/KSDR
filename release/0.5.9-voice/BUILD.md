# KSDR 0.5.9-voice

Install ksdr.bin via the BSVV Launcher. Existing saved NFM settings remain valid. A previous version did not record the mode in use before starting digital reception.

## Board checks

1. With live reception at 102.632702 MHz and digital decoding off, tap Use WFM beside the frequency. The exact frequency stays unchanged. Check for WFM, 190 kHz bandwidth, 100 kHz step and SQL -100. The shortcut is hidden during scanning, replay, SD activity and exclusive RTL-TCP use.
2. Use the keypad to enter the actual frequency of a confirmed local FM station. Mode also offers the nearest 100 kHz grid point, 102.600 MHz in this example. That is a suggestion only.
3. Check for ksdr_mode DSP applied mode=WFM bw=190000 decoder=0 and ksdr_rsp mode=WFM. If programme audio is absent, collect 15 seconds of logs and a CU8 clip while tuned to the verified station.
4. Start a digital decoder from WFM, then stop it. Check WFM and the previous bandwidth return. Frequency, gain, tuning step and volume stay at their latest values. This also applies when recalling a digital memory. Explicit analogue selections override the previous mode.

ESP-IDF 5.5.5 ESP32-P4 build. Run sh tests/run_mode_return.sh for the host test with stubbed synchronization and receiver availability. It exercises the firmware's mode changes and save snapshot, without physical NVS or USB. Host tests cannot verify actual FM audio, display operation or RF tuning.
