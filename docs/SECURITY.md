# Security design

## Network

Wi-Fi and online media are optional and require explicit consent. The firmware does not start an access point, request IP geolocation, accept remote configuration or send telemetry. SNTP uses `pool.ntp.org` when the user enables Wi-Fi; SNTP time is unauthenticated, and a manual clock is always available.

Media downloads and streaming use ESP-TLS with the ESP-IDF certificate bundle (certificate chain and hostname verification), refuse redirects and unknown content lengths, and enforce byte, time and I/O bounds. [Audio and storage](AUDIO.md)

## Credentials

Wi-Fi credentials are kept in RAM only (`WIFI_STORAGE_RAM`, Wi-Fi NVS disabled). They are never written to flash or logged. The controller zeroizes its command copy after use. After a power loss or restart, the user re-enters credentials to reconnect; a valid clock survives warm resets. Persisting credentials would require flash encryption or NVS encryption, both of which burn eFuses irreversibly and need a separate production security design.

## Stored data

NVS namespace `nuros` holds the preference blob and the alert high-water mark. Validation checks the schema version, blob size, finite coordinates, enumerations, ranges and flags. Missing settings start first-run setup; invalid or unreadable settings show a storage error and start setup with defaults. NVS writes occur on the controller task, never on the UI task, and only on Save or once per delivered alert.

Location and prayer preferences are not encrypted at rest. A person with physical flash access can read them. Flash encryption, secure boot and eFuse provisioning are deliberately not enabled.

## Files and inputs

User text input is bounded (coordinates, rules, SSID, password). Custom timezone rules are validated against a strict POSIX subset before use. Media uses fixed or digest-derived paths under `/sd/nuros`, a size-bounded staging file and SHA-256 verification before promotion. User-supplied WAV files are treated as untrusted input and checked against the supported header and size limit. The firmware never deletes user files. Formatting is limited to a card that has no readable FAT volume. It requires a confirmation on the device, and the firmware verifies that the card is the one the user confirmed. [Format recovery](STORAGE.md#format-recovery)

## Factory reset and recovery

Factory reset requires a separate confirmation screen. It erases the `nuros` namespace (or, if the NVS partition cannot be initialized, the NVS partition) and restarts. SD files are preserved. The task watchdog restarts a hung UI or controller task; panics leave a core dump in flash. Firmware cannot guarantee electrical states before or during initialization. [Hardware](HARDWARE.md)

## Reporting

Diagnostics should contain the firmware version, profile, resource totals and error codes. Keep credentials, private coordinates and flash backups out of issue reports. [Vulnerability reporting](../SECURITY.md)
