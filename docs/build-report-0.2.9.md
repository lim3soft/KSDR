# KSDR 0.2.9 portal CA rotation

KSDR stores the portal CA with the IPv4 address it was created for. When the portal starts on a different IPv4 address, it generates a new CA, saves it over the previous record and issues a new server certificate for that IP. An unchanged address reuses the stored CA. On upgrade from 0.2.8, the firmware retires the old device-wide CA after committing the new record.

The server prints the public CA in the console log. Local browser trust needs to be updated for each new CA. A firmware change cannot remove certificates already imported into a browser or operating-system trust store.

The ESP32-P4 app image was built with ESP-IDF 5.5.5. Host tests exercise generation, cross-trust rejection, and same-IP reuse and address-change rotation with mocked NVS. Live DHCP changes and Chrome access need confirmation on the device.
