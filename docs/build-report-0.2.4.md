# KSDR 0.2.4 Wi-Fi maintenance build

The ESP32-P4 build uses ESP-IDF 5.5.5, KSDIY BSP 1.3.2 and ESP-Hosted 2.12.9. The C5 board settings and ESP-Hosted package match the local BSVV Launcher and Meeting Desk projects.

A station connection attempt no longer queues a disconnect immediately before starting the new connection. Explicit cancellation and timeout clean up the previous attempt before trying the next profile. The station gives DHCP up to 15 seconds. Scan errors and connection failures are surfaced on the touchscreen, and enabled Wi-Fi retries after a startup failure. Credentials are omitted from error messages.

The native UI fixture exercised scan, password entry and saved-network menus. Live association, DHCP, hotspot startup and HTTPS need validation on the board. Start with **Portal → Scan networks** and verify that a known AP appears. Join it, wait for a LAN address, enable the portal and use the displayed HTTPS URL. To validate the hotspot, enable the portal when saved networks are out of range and check for **BSVV-SDR**. Capture the touchscreen status or C5 transport logs if any step fails.
