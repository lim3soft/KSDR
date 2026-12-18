# KSDR 0.2.7 Hosted Wi-Fi update

The board log showed a scan request submitted within 2 ms of the station-start event. The ESP-IDF station-start handler's MAC address request then timed out. A ScanDone event arrived, followed by RPC timeouts for scan count, cleanup and stop.

KSDR now waits for the default network-interface handlers to finish processing station startup before scanning or joining. Mode changes wait for the interface stop events. Scanning uses the non-blocking C5 command and waits up to 25 seconds for ScanDone. The event carries the access-point count, removing the separate scan-count RPC. KSDR requests at most 20 records. The previous cleanup RPC after a failed retrieval is omitted to avoid an additional timeout on an unresponsive link.

The ESP32-P4 app image uses ESP-IDF 5.5.5 and the KSDIY ESP-Hosted configuration. The native UI test covers rendered scan errors, rescan and network selection using fixtures. The C5 transport timing still needs validation on physical hardware. Update the KSDR entry through the launcher, open **Portal → Scan networks**, wait for the results, select the SSID and check for a DHCP address. If it fails, retain the log from the station-start event through the resulting KSDR status. The app update leaves the C5 firmware untouched.
