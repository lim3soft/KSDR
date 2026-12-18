## KSDR 0.5.9-voice · KSDIY ESP32-P4C5

**BSVV Launcher users** should install only **ksdr.bin** through App Library. The standalone ZIP contains a bootloader and partition table for a dedicated board. Flashing that layout over a launcher installation can erase access to installed apps.

- Restore analogue mode and bandwidth after stopping a digital decoder.
- Save the analogue settings while decoding and log the actual DSP configuration.
- Switch to WFM at the current frequency with the new touchscreen button.

The ESP-IDF 5.5.5 build passed image verification, host mode-switch tests and 24 synthetic RSP1 FM cases. **RSP1 reception remains experimental.** Live WFM and NFM audio on RSP1 and mode restoration on the physical board still require confirmation.

[Quick start and screenshots](https://github.com/lim3soft/KSDR/blob/v0.5.9-voice/README.md) · [Board checks](https://github.com/lim3soft/KSDR/blob/v0.5.9-voice/release/0.5.9-voice/BUILD.md) · [Digital decoder limits](https://github.com/lim3soft/KSDR/blob/v0.5.9-voice/docs/digital.md)

This voice build includes mbelib for clear digital voice. Review the included codec copyright and patent notice. KSDR is receive-only. Use remote services only on a trusted network.
