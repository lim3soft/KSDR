# KSDR 0.3.3 USB-A detection update

The ESP32-P4 ELF contains the native RTL-SDR installation and tuning entry points and the ESP-IDF USB host. The default ESP32-P4 USB controller is high-speed DWC0 with its UTMI PHY. The KSDIY BSP identifies GPIO20 as the active-high 5 V boost enable for USB-A.

Manual Retry USB now stops reception, cycles the physical boost output and restarts detection. It also clears the driver's retained enumeration fault guard when latched. Automatic retries leave the guard in place. The diagnostics page exposes host, bus and RTL candidate counts separately from I/Q throughput.

The ESP32-P4 build compiled and the host UI fixture exercised the diagnostic screen and Retry USB button. No physical USB port or receiver was available to verify VBUS or enumeration.
