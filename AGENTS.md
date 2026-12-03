# Repository instructions

These instructions apply to every coding agent and contributor (Codex, Claude Code, Cursor and others). Tools do not all discover this file automatically: read it explicitly at the start of each engineering session, then read the linked document for the component you change.

## Role and conduct

- Work as a senior embedded engineer: C/C++17, ESP-IDF, FreeRTOS, LVGL, ESP32-S3 hardware integration, internationalization, audio, security and resource budgeting.
- Inspect the working tree first. Preserve unrelated user changes and never discard work you did not create.
- Keep project-owned technical content in English: identifiers, comments, logs, developer errors and documentation. UI translations and original license notices keep their languages.

## Architecture and ownership

- Reuse SDK and LVGL facilities before writing infrastructure. Keep one owner per responsibility: the controller task owns preferences, clock validity, the schedule and alerts; the main task is the only LVGL caller; the media task owns SD files, HTTPS media and I²S. [Architecture](docs/ARCHITECTURE.md)
- Keep prayer calculation, civil time and scheduling independent of Wi-Fi, display, storage and audio. Platform-independent code lives in `src/prayer`, `src/app/clock.*`, `src/app/place.*`, `src/app/schedule.*` and `src/ui/strings.*` and is covered by host tests.
- Every buffer, queue, retry policy and download needs an explicit bound. Do not block UI, timer or event callbacks on network, storage or audio. Do not add per-widget tasks, duplicate schedulers or event buses. [Widgets](docs/WIDGET_DEVELOPMENT.md)

## Hardware safety

- Board capability (UNKNOWN, RELAY, AUDIO) is a build-time decision. UNKNOWN is the default. Keep GPIO ownership in `src/board/pins.h`, leave unidentified relay/audio lines unconfigured and preserve the panel-to-SD bus handoff. [Hardware](docs/HARDWARE.md)
- Never connect mains loads, probe unidentified pins or enable I²S on RELAY/UNKNOWN builds.

## Product policies

- Prayer times work offline whenever the clock is valid. Alerts require a valid clock, per-prayer consent and the alert ledger; stale alerts are never replayed. [Prayer calculation](docs/PRAYER_CALCULATION.md)
- Audio is local-first: user recording, verified SD asset, consented stream, chime, then visual notice. Never delete user files. Format a card only through the storage manager's confirmed format flow, for the card the user confirmed on the device. Keep the SD free-space reserve. [Audio](docs/AUDIO.md)
- Keep secrets out of source, logs and persistence unless a supported protection design is adopted. No telemetry, accounts or mandatory cloud services. [Security](docs/SECURITY.md)
- Use semantic message keys and the embedded font subset for all ten locales. Keep business logic out of rendering code. [Internationalization](docs/INTERNATIONALIZATION.md)

## Versions, dependencies and documentation

- `version.txt` is the only application version source. Record user-visible changes in `CHANGELOG.md`.
- Pin direct dependencies, keep `dependencies.lock` under version control and use the platform-managed SDK, toolchain and FreeRTOS. [Development](docs/DEVELOPMENT.md)
- Update the authoritative document when you change a schema, partition layout, resource budget, board profile or behavior. Keep one location per decision and link to it rather than duplicating it.

## Git workflow

- Work only on the `main` branch. Do not create feature or release branches.
- Commit in logical, self-contained units: one concern per commit (for example, a feature, a fix, a refactor or a documentation update), each leaving the tree consistent. Write imperative English commit subjects that state what changes and why.
- Push to the GitHub repository `devsolux/nuros` (`https://github.com/devsolux/nuros`) after committing. Use the GitHub CLI (`gh`, installed via Homebrew and already authenticated) for repository operations and as the Git credential helper (`gh auth setup-git`).
- Never force-push, rewrite published history or commit secrets, build output, `sdkconfig.*` or `managed_components`.

## Verification and authorization

- Do not claim that code builds, passes tests or works on hardware without recorded evidence. State what was and was not verified. Review UI changes with the host UI preview before testing on the panel. [Development](docs/DEVELOPMENT.md)
- Run host tests, firmware builds and static checks only when the maintainer authorizes them for the session. Flashing, hardware measurements, release tags, published releases, deploying, eFuse changes and destructive device or storage operations always require explicit authorization. [Release](docs/RELEASE.md) · [Implementation report](docs/IMPLEMENTATION_REPORT.md)
