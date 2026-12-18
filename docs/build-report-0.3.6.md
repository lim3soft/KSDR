# KSDR 0.3.6 scanner, DMR and portal update

The ESP32-P4 firmware was built with ESP-IDF 5.5.5. The native host UI exercised fixed DMR slot selection, uninterrupted range scan through a strong fixture signal, and passing the continuous option into LoRa sweep. The LoRa sweep skips active-packet dwell extensions in that mode. Packet reception may be truncated by a channel change.

The separately linked host vocoder decoded a clear DMR Slot 2 recording to 699,840 samples at 48 kHz. Selecting Slot 1 for that recording did not meet the positive audio test threshold. The standard distributable firmware omits the external vocoder. Speaker output on the board remains unverified.

The WebSDR HTTPS task stack increased from 12 to 16 KiB. Its PCM scratch buffer moved off the task stack. Login stage and boot reason logging omit authentication data. These are mitigations and diagnostics. The cause of the original reboot remains unconfirmed without the serial trace.
