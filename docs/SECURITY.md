# Security design

## Network

Wi-Fi is optional and off by default; turning it on is the consent for online media. Downloads and streaming of the selected recordings (the Adhan and the Fajr Adhan) are then allowed by default, and each has its own switch. A picker preview fetches only the recording the user taps. [Defaults and consent](AUDIO.md#defaults-and-consent) The firmware does not start an access point, request IP geolocation, accept remote configuration or send telemetry. SNTP uses `pool.ntp.org` when the user enables Wi-Fi; SNTP time is unauthenticated, and a manual clock is always available.

Media downloads and streaming fetch only release assets of this repository, at URLs built from the embedded catalog. They use ESP-TLS with the ESP-IDF certificate bundle (certificate chain and hostname verification) on every hop. At most three redirects are followed, each manually, and each only to `github.com` or GitHub's release asset hosts over HTTPS; a response with repeated `Location` headers is refused. Responses need the exact catalog length, and byte, time and I/O bounds apply. Requests carry no credentials or device identifiers, but GitHub sees the public IP address and which recording is requested. [Network rules](AUDIO.md#network-rules)

## Credentials

Wi-Fi credentials are kept in RAM only (`WIFI_STORAGE_RAM`, Wi-Fi NVS disabled). They are never written to flash or logged. The controller zeroizes its command copy after use. After a power loss or restart, the user re-enters credentials to reconnect; a valid clock survives warm resets. Persisting credentials would require flash encryption or NVS encryption, both of which burn eFuses irreversibly and need a separate production security design.

## Stored data

NVS namespace `nuros` holds the preference blob and the alert high-water mark. Validation checks the schema version, blob size, finite coordinates, enumerations, ranges and flags. Missing settings start first-run setup; invalid or unreadable settings show a storage error and start setup with defaults. NVS writes occur on the controller task, never on the UI task, and only on Save or once per delivered alert.

Location and prayer preferences are not encrypted at rest. A person with physical flash access can read them. Flash encryption, secure boot and eFuse provisioning are deliberately not enabled.

## Files and inputs

User text input is bounded (coordinates, rules, SSID, password). Custom timezone rules are validated against a strict POSIX subset before use. Media uses digest-derived paths under `/sd/nuros`, a size-bounded staging file and SHA-256 verification against the embedded catalog before promotion. A card copy plays only after its digest was verified on the current mount. A download that fails verification is kept as `<sha256>.bad`. A persisted selection must be a well-formed asset name; a name the catalog does not list selects the chime, or for Fajr the general Adhan. User-supplied WAV and MP3 files (`adhan.*`, `adhan-fajr.*`) are treated as untrusted input. WAV files must match the supported header, MP3 files must start with an ID3v2 tag or frame header, and both are limited to 16 MiB. The decoder rejects unsupported channel counts and sample rates. The firmware never deletes user files. Formatting is limited to a card that has no readable FAT volume. It requires a confirmation on the device, and the firmware verifies that the card is the one the user confirmed. [Format recovery](STORAGE.md#format-recovery)

## Factory reset and recovery

Factory reset requires a separate confirmation screen. It erases the `nuros` namespace (or, if the NVS partition cannot be initialized, the NVS partition) and restarts. SD files are preserved. The task watchdog restarts a hung UI or controller task; panics leave a core dump in flash. Firmware cannot guarantee electrical states before or during initialization. [Hardware](HARDWARE.md)

## Reporting

Diagnostics should contain the firmware version, profile, resource totals and error codes. Keep credentials, private coordinates and flash backups out of issue reports. [Vulnerability reporting](../SECURITY.md)
