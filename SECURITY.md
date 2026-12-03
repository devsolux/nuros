# Security policy

## Supported version

NurOS is currently in early development. Security fixes are applied to the latest code on the `main` branch.

## Reporting a vulnerability

Use GitHub's private vulnerability reporting feature for this repository. Include:

- the affected commit or version;
- the hardware and build profile;
- reproducible steps;
- the security impact;
- relevant logs or proof of concept; and
- a suggested mitigation, when available.

Please allow reasonable time for investigation before public disclosure. A maintainer will acknowledge the report, assess its impact, and coordinate a fix and disclosure timeline.

## Sensitive data

Keep credentials, personal locations and access tokens out of logs and issue reports. Wi-Fi passwords are persisted only in builds with NVS encryption; otherwise they last until the next restart. [Security design](docs/SECURITY.md)
