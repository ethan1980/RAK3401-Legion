# Changelog

## 0.7.4 - 2026-12-27

- Update the Meshtastic base to v2.8.4.518d1da Alpha.

## 0.7.3 - 2026-12-04

- Port the patch series to the approved Meshtastic v2.8.3.65961e2 Alpha release and C++20, preserving the upstream SX126x refactor, queue replacement/eviction behavior and CC310/ISR protections.
- Add last-direct sample age and recent/SNR ordering to `/zerohop`; keep bounded coherent pagination and RF provenance checks.
- Add physical-frame `/hopstats` and collision-aware relay-byte `/relays` with explicit unknown and other buckets.
- Add four RAM-only WATCH targets, passive measurements and four captured statistics pages; separate physical RF, direct signal and decoded-port sample scopes.
- Add read-only `/sys` for cached reset reason, uptime, heap and the current task's stack margin in bytes.
- Reuse serialized CC310 sessions within a 100 ms idle window; close expired/failed sessions and wake/cap main-loop idle scheduling.
- Bound serial API reader work without discarding partial frames. Compile DEBUG traces out of production while retaining INFO and faults; optional developer profiling remains off.
- Expand parser, RF context, snapshot, saturation, SDK lifecycle and release-contract tests. Update command syntax, README and both illustrated manuals (edition 1.8).
- Mark this image and its new features pending HW; preserve historical test observations and previous release downloads.

## 0.7.2 - 2026-11-23

- Clarify command syntax with full node ID or short-name placeholders; separate examples and update both manuals to edition 1.7.

- Rebase Legion onto Meshtastic nightly 2.8.3.d0f4096; retain upstream CC310 signing acceleration, startup LoRa validation and interrupted XModem transfer recovery.
- Accept full node IDs or short names in all targeted commands, including peer selection for trace, ignore/unignore and guard clear.
- Add `/daily` for the last closed MeshHealth cut and `/position` for local position and configured publication.
- Add `/listchannels` beside channel creation/deletion, preserving real one-based positions.
- Extend `/components` with since-boot preference-save counters.
- Add verified `/arm permanent` startup persistence; ordinary `/arm` and `/disarm` clear it.
- Document `/dracarys` in the command reference and a new illustrated chapter in both manuals.
- Update both illustrated manuals and distinguish inherited HW observations from pending 0.7.2 tests.
- New commands are tested on HW; the base migration and new signing path retain pending verification. Software and cross-compilation checks accompany the release.


## 0.7.1 - 2026-11-20

- Rebase on Meshtastic `2.8.3.a8f6f58` and use official bulk SPI at 8 MHz.
- Bugfixes: daily report. Estimate unique activity above 768 tracked nodes and
  keep comparable MeshHealth cuts scoreable, with `~` marking estimated data.
- Clean failed-save staging files when the flash supply guard permits.
- Add passive LegionRF warnings for empty fixed coordinates after 5 minutes,
  repeating every 12 hours and stopping silently on correction.
- Update the README and both illustrated manuals. Mark operation tested on HW.

## 0.7.0 - 2026-11-13

- Extend DAILY with the battery balance and a passive 24-hour MeshHealth score.
- Add `/arm` and `/disarm` for joint APC and antispam control.
- Add automatic CPU thermal hibernation and LegionRF hibernation notices.
- Update the Spanish and English illustrated manuals.

## 0.6.6 — 2026-11-07

- Add persistent exact long-name ignores with RAM-only tracking of announced NodeIDs.
- Add targeted `/scramble` on LegionRF for 60 minutes of radio, Bluetooth and USB data silence with automatic restart.
- Keep the 0.6.5 Meshtastic base and update both illustrated manuals.

## 0.6.5 — 2026-11-06

- Pin the approved Meshtastic v2.8.2.d5f1619 base; discard 4c89b69.
- Combine APC S1 and S2 per-packet RF selection; preserve nominal protected traffic,
  first/changed NodeInfo and retries; expose RF diagnostics on APC report page 7.
- Add RAM-only primary broadcast-text antispam with OBSERVE at boot, manual ON,
  `/guard` status/modes/clear, and paginated `/spamlist` on private LegionRF.
- Check receive dispatch, duplicate relays and already encrypted queued packets.
- Include antispam mode and enforced or simulated quarantines in the 24-hour DAILY summary.
- Keep the existing application-only DFU/UF2 and rescue reserve contract.
- Defer scramble to 0.7.0. OTA installation and new commands tested on hardware;
  S2 RF output and energy savings have not been instrumentally measured.
- Standardize `/guard` as `/guard action !nodeid`, aligned with `/apc`, tested in software.

## 0.6.1 — 2026-10-28

- Publish the stable `2.8.2.Legion0.6.1` release on Meshtastic `c39728e`.
- Make ignore, unignore and ignorelist individual commands with an explicit executor ID.
- Add createch/deletech for verified secondary-channel changes; protect the primary
  and LegionRF, preserve slot indices and disarm APC after a successful change.
- Add components for CC310, radio SPI and REG1; keep boot focused on startup evidence.
- Add the private daily APC/backup reminder, counted from each boot.
- Update command documentation and the illustrated friendly manual in Spanish and English.

## 0.6.0-alpha.1 — 2026-10-24

- Migrate to Meshtastic 2.8.2 develop at `e039e34`, including its BLE OTA reset fix.
- Add APC (Adaptive Power Control) S1: OBSERVE, SHADOW, ON, OFF and status pages;
  battery-based optional relay budgets, nominal RF output and boot OFF.
- Add remote `/trace` with asynchronous outbound/return paths and timeout handling.
- Add read-only `/boot` diagnostics and CC310 packet SHA/ACK-proof HMAC acceleration.
- Add read-only backup freshness with changed-block names and explicit replacement.
- Keep command/APC timing available across long uptime and clock rollover.
- Publish as an experimental alpha, identified as `2.8.2.LGN0.6.0a1`.

Current hardware status is summarized in the [README](README.md#what-legion-adds).

## 0.5.1 — 2026-10-19

- Confirm low battery with eight readings below 3.50 V, checked every 20 seconds.
- Preserve five-second sampling and independent VDD, TX and flash protection.
- Advertise `2.8.2.Legion0.5.1`.

## 0.5.0 — 2026-10-19

- Add remote text, scheduled reboot, direct-peer directory and ignored-node tools.
- Enable nRF52840 REG1 DC/DC after successful SoftDevice initialization.
- Retain bulk SPI, energy recovery, private telemetry and manual rescue.

## 0.4.2 — 2026-10-16

- Correct private telemetry formatting and consistent Legion firmware identification.
- Retain the working nRF Connect OTA path and manual rescue features.

## 0.4.0 — superseded

- Introduce explicit manual rescue backup, configuration/identity/fixed-position
  restoration and the private recovery notice.

## 0.3.5 and earlier — superseded

Earlier releases introduced radio SPI optimization, energy recovery, verified
preference writes and private telemetry. Source history remains available;
superseded download packages have been withdrawn.
