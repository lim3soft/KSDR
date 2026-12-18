# KSDR 0.3.2 scanner startup

The previous scan button used the same prompt for simulation, USB disconnection, unavailable I/Q and active LoRa monitoring. LoRa starts off at boot. Auto Scan now reports each live receiver blocker separately and takes over from LoRa after validating the scan request.

The ESP32-P4 firmware was built with ESP-IDF 5.5.5. The host LCD fixture covers default LoRa state, the three blocked scan cases, the LoRa to Auto Scan handoff and scan stepping, hold, resume and stop. Live RTL-SDR scanning remains subject to board validation.
