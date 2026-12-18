# KSDR 0.3.0 WebSDR tuning

The authenticated portal can submit a new frequency in Hz. The receiver normalizes it through the same RTL-SDR driver API as the touchscreen and updates only the frequency under its state lock. The snapshot reports the requested and applied frequency. Browser monitoring retains the existing FFT, waterfall and PCM endpoints.

The portal starts in monitor-only mode. **Allow web tuning** grants access to the signed-in administrator. **Monitor only** revokes it on the touchscreen. The initial password-change session cannot tune.

The ESP32-P4 app image was built with ESP-IDF 5.5.5. Host fixtures exercised the touchscreen permission controls, browser permission changes, out-of-range input rejection and synchronized frequency display. Live tuning and audio playback through the board still need validation.
