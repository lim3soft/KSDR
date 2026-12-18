# KSDR 0.3.1 connection indicator and scanning

The app image was built with ESP-IDF 5.5.5 for KSDIY ESP32-P4. The RTL button uses the existing driver's connected state. The scan uses the active demodulator, waits for the requested tuner frequency, allows 500 ms before detection, and uses the measured channel level to hold. The hold releases after 1.5 seconds below threshold. The user can set the range and step. Scan timing and detection performance on the real dongle remain unmeasured.

The native host fixture verified the green connection button, disconnected state, channel stepping, signal hold, automatic resume and explicit stop. The screenshots use simulated device status and signals.
