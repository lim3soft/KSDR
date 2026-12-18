# KSDR 0.2.6 Wi-Fi scan maintenance build

The scanner uses the C5 driver's default dwell timing, retries a generic or transient scan-start failure once, and bounds the number of access-point records read over ESP-Hosted. Saved networks omitted from the bounded list remain eligible for association. The scan page distinguishes C5 initialization, station mode, station start, scan start, count and result retrieval errors.

The ESP32-P4 image was compiled using ESP-IDF 5.5.5 and KSDIY BSP 1.3.2. The LVGL host fixture validates that a staged error appears and that using Scan again can render a network list from a successful scan result. USB and C5 hardware are unavailable in the development environment, so scan and association still need a board test.

Install the app-only image through BSVV Launcher, then open **Portal → Scan networks**. Select a nearby SSID and enter its password. If scanning still fails, capture the entire on-screen status. If it reports C5 init, test whether the launcher's own Wi-Fi hotspot works on the same boot sequence. Install the standalone bootloader only on a dedicated board with authorization to replace its existing firmware.
