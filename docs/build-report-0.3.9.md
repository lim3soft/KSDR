# KSDR 0.3.9 DMR signal path

DMR uses a flat FM discriminator after the channel filter and bypasses analogue audio smoothing and squelch. Analogue modes and APRS keep their existing DSP behavior. The Digital panel identifies codec availability and displays the amount of clear voice PCM produced by a voice-enabled build.

The standard ESP32-P4 firmware compiled with ESP-IDF 5.5.5. The native UI fixture verified the codec and activity indicators, and analogue DSP regression checks passed. See the test log for the DMR I/Q fixture results. Physical RF, speaker playback and timing on the board need validation.
