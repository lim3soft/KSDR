# KSDR 0.3.7 screen and receiver controls

The display uses the BSP backlight control and the AXP2101 short-press event. The app does not suspend the MCU or the receiver. The scanner state is updated even when display rendering is skipped. Touch is disabled while the backlight is off.

The receiver toolbar stops an active frequency or LoRa sweep. Stop RX stops the USB stream on the receiver task, clears decoder and recording activity and pauses processing. RX On restarts receiver processing using the current settings.

The native UI fixture exercised screen blank and wake, scan progress while blank, toolbar Stop and the receiver pause and resume UI. Prior changes for continuous sweep, DMR slots and HTTPS login diagnostics are included. The physical power button, USB stream pause and reconnect need on-board validation.
