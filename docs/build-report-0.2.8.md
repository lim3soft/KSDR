# KSDR 0.2.8 HTTPS portal update

The old server certificate was self-signed, regenerated at boot and lacked a SAN for the portal IP. KSDR now generates a persistent device-specific CA and signs a portal certificate containing the actual IP as its SAN. A DHCP address change regenerates the server certificate. The portal still requires HTTPS for credentials and sessions.

The ESP32-P4 firmware was built with ESP-IDF 5.5.5. The host test exercises the firmware's certificate generator with host randomness. OpenSSL strict verification passed for 192.168.1.44 and 192.168.4.1 and rejected the LAN certificate for 192.168.1.45. A local OpenSSL server using the generated LAN certificate and DER key completed an HTTPS request with curl using the exported CA. The device's serial certificate export and a direct Chrome connection to the board still need hardware validation.
