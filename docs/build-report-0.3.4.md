# KSDR 0.3.4 Blog V4 Lite stream startup

The reported USB ID 0bda:2838 and the R828S profile show successful USB enumeration and identification. KSDR's previous stream-start condition accepted the R828D Blog V4 only. The condition now also accepts the dedicated Blog V4 Lite profile. Frequency, tuner initialization and stream configuration remain under the driver's selected profile.

The ESP32-P4 firmware built successfully with ESP-IDF 5.5.5. The host regression tested KSDR's profile gate. Driver profile, multi-device, band and USB guard suites passed. The bundled general policy host test requires the absent smoke_soak_scope.h fixture header. Physical I/Q reception on the user's R828S receiver remains unverified.
