# Release process

`version.txt` supplies the firmware version to the ESP-IDF application descriptor. Release notes live in the changelog; the 1.0.0 entry is unreleased. [Changelog](../CHANGELOG.md)

## Qualification gates

A release candidate requires recorded evidence for each gate. Record results, commands, tool versions, artifact hashes and blockers in `docs/QA_REPORT.md`. A hardware result applies only to the documented board revision.

1. **Source and dependencies.** Exact commit, unchanged dependency lock, license review of every distributed asset.
2. **Builds.** Clean builds of `nuros-unknown`, `nuros-relay` and `nuros-audio`, with image and partition sizes.
3. **Host checks.** Host unit tests with sanitizers, documentation link check, font coverage check and static analysis.
4. **Hardware identity and safety.** Board revision, flash and PSRAM size, capability variant, safe inactive behavior of relay/audio lines, backup and recovery path.
5. **Functional behavior.** First-run setup offline, clock sources and invalid-time suppression, DST and clock jumps, alert deduplication across restarts, all ten locales, settings persistence and factory reset.
6. **Storage and media.** Card states (none, full, read-only, removed, corrupt), download interruption and resume, MP3 playback at each sample rate in the catalog, streaming start time, failures and redirects, automatic download retries, picker previews, the Fajr recording at Fajr, playback cancellation and fallbacks on AUDIO hardware. [Scenarios](AUDIO.md#scenarios)
7. **Resources.** Measured heap minimum, largest DMA block, PSRAM use, stack headroom, CPU load, display underflow and audio underruns compared with the budgets. [Resource budgets](ARCHITECTURE.md#proposed-resource-budgets)

Release eligibility requires all gates to pass without unresolved release-blocking defects or safety issues.

## Publishing

Day-to-day commits go to `main` and are pushed to `devsolux/nuros` as described in the repository instructions. For a release, update the changelog date, then tag `v<version>` from the qualified commit on `main`. Tagging, publishing a GitHub release or binaries and deploying to devices each require explicit maintainer authorization. Retain the backup and recovery procedure for every hardware trial. [Installation and recovery](INSTALLATION.md)
