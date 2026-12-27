# Legion 0.7.4

Legion 0.7.4 moves from Meshtastic **v2.8.3.65961e2** to **v2.8.4.518d1da Alpha**
and reports **`2.8.4.Legion0.7.4`**.

---

# Legion 0.7.3

Legion 0.7.3 uses the approved Meshtastic **v2.8.3.65961e2 Alpha** release,
pinned to `65961e2cd524f1746e855357c1991a9d3f639892`, and advertises
**`2.8.3.Legion0.7.3`** on the RAK3401 1W with RAK13302.

- **Direct peer recency.** `/zerohop (!nodeid | shortname) [page] [snr | recent]`
  adds the age of the last qualified direct sample and optional recent-first
  ordering. The existing direct-RF qualification, 128-row bound and captured
  pagination remain.
- **Hop statistics.** `/hopstats !nodeid | shortname` counts physical RF frames
  by hops 0–7 and unknown. Duplicate and own-origin RF copies count; local
  API/MQTT ingress and temporary radio profiles do not.
- **Last relays.** `/relays (!nodeid | shortname) [page]` captures the top 16
  on-wire relay-byte buckets, two per page, with unknown/other counters and
  collision-aware local names. A byte is not a complete NodeID.
- **WATCH.** `/watch add|del|reset (!nodeid | shortname) (!peerid | shortname)`,
  `/watch list !nodeid | shortname` and
  `/watch stats (!nodeid | shortname) (!peerid | shortname) [page]` observe up
  to four full IDs in RAM. Four report pages cover physical traffic, confirmed
  direct signal, hops and separately labeled decoded-port samples. No probes
  or additional decryption. Reboot clears the list; permanent radio changes
  keep targets and restart measurements.
- **System diagnostics.** `/sys !nodeid | shortname` reads cached reset evidence,
  uptime, heap and the current task's minimum stack margin in bytes. Unsupported
  values stay `NA`; the query does not write flash or alter backup status.
- **Internal work.** Adapts the patch series to C++20 and the new radio/queue
  interfaces, preserving upstream CC310 and interrupt/variant LTO guards.
  Coordinates a 100 ms warm CC310 idle window and bounds serial API reader
  dispatches. Production DEBUG traces are compiled out; INFO and faults remain.
  Optional developer timing summaries are disabled in release assets.

All selectors continue to accept **`!nodeid | shortname`**. The pipe means “or”
and is not typed. Names such as PSVR/AZTH are examples only. Peer names must
resolve uniquely and are revalidated. See [Commands](COMMANDS.md) for precise
field meanings, sample denominators, limits and pagination. Both illustrated
manuals are updated to edition **1.8** with the tools in their corresponding
sections.

**HW status:** the 0.7.3 base migration, new reports and optimizations were
confirmed on hardware by the owner on 15 December 2026, including OTA completion
with this build. Previous command and permanent-arming observations belong to
earlier versions. Automated host and compiled-image checks do not establish RF
output, range, current consumption or battery savings.

Use the **UF2 over USB** or **OTA ZIP with nRF Connect** from this release's
assets. They are application-only packages and preserve ordinary preferences
and the rescue reserve. Backups remain explicit. Existing APC/antispam and
saved permanent arming keep their startup checks and fresh-session behavior.
Previous releases remain available for rollback.

[Commands](COMMANDS.md) · [Automatic features](AUTOMATIC-FEATURES.md) ·
[Manual en español](docs/Legion-Spanish-friendly-user-manual.pdf) ·
[English manual](docs/Legion-English-friendly-user-manual.pdf)

---

# Legion 0.7.2

Legion 0.7.2 uses Meshtastic nightly **2.8.3.d0f4096**, pinned to
`d0f4096788545fb3c5e22d2a7e52ac6c268caac1`, and reports **`2.8.3.Legion0.7.2`**
on the RAK3401 1W with RAK13302.

Command references use `!nodeid | shortname`: select the full ID or the node's
actual short name. PSVR and other names in examples are illustrative. The PDF
manuals use the same notation (Spanish: `!nodeid | nombrecorto`).

- **Short-name selection.** All targeted commands accept `!nodeid` or the
  node's short name, for example `/telemetry PSVR`. Existing ID syntax remains.
  Trace, ignore/unignore and guard clear also resolve peer short names; use the
  full ID when a name is missing or ambiguous. Duplicate executor names can
  select more than one Legion on the same private channel.
- **DAILY on demand.** `/daily !nodeid | shortname` reads the last closed 24-hour MeshHealth
  cut, including age, score/reference status and estimate markers. It does not
  start a fresh cut or move the automatic reporting schedule.
- **Position.** `/position !nodeid | shortname` reports local coordinates, validity, fixed/live
  mode, effective precision and configured LoRa/MQTT publication.
- **Channel directory.** `/listchannels !nodeid | shortname` lists enabled configured channels
  with their real one-based positions, beside the existing create/delete tools.
- **Component counters.** `/components !nodeid | shortname` adds preference saves checked,
  identical saves skipped, completed saves and failures since boot.
- **Permanent arming.** `/arm permanent !nodeid | shortname` saves verified automatic arming of
  APC S1+S2 and antispam after restart. Ordinary `/arm` and `/disarm` clear that
  preference. Runtime statistics and quarantines start fresh after boot.
- **Command reference.** `/dracarys` is documented in
  [Commands](COMMANDS.md#dracarys) and its own illustrated chapter in both manuals.
- **New nightly.** Keeps upstream CC310 XEdDSA signing acceleration with Legion's
  accelerator locking, improved LoRa-preset validation at startup and restart of
  interrupted XModem transfers. Crypto dependencies follow the pinned nightly.

**Tested on HW:** the owner confirmed the new 0.7.2 commands, short-name
selection, SAVE fields and permanent arming on 23 November 2026.
The activation spelling is corrected to `/dracarys` in this build.
**HW status:** the owner confirmed separate validation of the base migration
and new signing path on hardware on 15 December 2026.
RF output, range, consumption and energy savings have not been measured.

Install the **OTA ZIP with nRF Connect** or the **UF2 over USB**. These are
application-only packages: they preserve the rescue reserve and ordinary
preferences, without a bootloader or SoftDevice update. Backups remain explicit.
APC defaults to OFF and spam to OBSERVE unless saved permanent arming restores
both after startup checks; APC always begins a fresh warmup and session.

[Commands](COMMANDS.md) · [Automatic features](AUTOMATIC-FEATURES.md) ·
[Manual en español](docs/Legion-Spanish-friendly-user-manual.pdf) ·
[English manual](docs/Legion-English-friendly-user-manual.pdf)

---

# Legion 0.7.1

Legion 0.7.1 uses Meshtastic v2.8.3.a8f6f58 and reports
`2.8.3.Legion0.7.1` on the RAK3401 1W with RAK13302.

- **Bugfixes: daily report.** MeshHealth keeps scoring complete days above
  768 tracked nodes. Estimated unique counts and scores carry `~`. The first
  comparable daily cut establishes the reference and normally shows `NA`.
- **Official bulk SPI at 8 MHz.** Uses Meshtastic's nRF52 SPI/EasyDMA path
  with Legion's configured bus clock and `/components` diagnostics.
- **Failed-save cleanup.** Removes the current attempt's temporary file after
  encoding, short-write, CRC32/length or rename failure when supply permits.
  Atomic configuration saves retain the previous file until replacement.
- **Passive fixed-position warning.** With fixed position enabled and coordinates
  `0,0`, LegionRF receives a warning after 5 minutes and then every 12 hours.
  Correcting the coordinates or disabling fixed position stops it silently.

The owner confirmed all Legion 0.7.1 functions tested on HW on 23 November 2026,
including failed-save cleanup, the fixed-position warning, commands and the DAILY score.

Install the OTA ZIP with nRF Connect or the UF2 over USB.

[Commands](COMMANDS.md) · [Automatic features](AUTOMATIC-FEATURES.md) ·
[Manual en español](docs/Legion-Spanish-friendly-user-manual.pdf) ·
[English manual](docs/Legion-English-friendly-user-manual.pdf)

---

# Legion 0.7.0 - quality-of-life update

Legion 0.7.0 uses Meshtastic v2.8.2.d5f1619 and reports
`2.8.2.Legion0.7.0` on the RAK3401 1W with RAK13302.

- **DAILY.** Shows battery change over 24 hours and MeshHealth, a 0-100
  comparison with the node's own LoRa activity. A long report uses two messages.
- **Arm and disarm.** `/arm !nodeid` and `/disarm !nodeid` set APC and
  antispam together and return one confirmation.
- **CPU thermal hibernation.** Sleeps after 3 minutes at 70 °C or above
  and restarts after two consecutive samples at 60 °C or below.
- **LegionRF notices.** Low-supply prewarning and recovery, and entry and
  recovery for Scramble and thermal hibernation, subject to TX checks.

**New features: pending hardware testing.** Use the OTA ZIP with nRF Connect
or UF2 over USB.

[Commands](COMMANDS.md) · [Automatic features](AUTOMATIC-FEATURES.md) ·
[Manual en español](docs/Legion-Spanish-friendly-user-manual.pdf) ·
[English manual](docs/Legion-English-friendly-user-manual.pdf)

---

# Legion 0.6.6 — emergency release

Legion 0.6.6 uses the same Meshtastic v2.8.2.d5f1619 base as 0.6.5 and reports
`2.8.2.Legion0.6.6`.

- **Ignore by name.** Save an exact long-name rule with
  `/ignore name !nodeid "Long name"`. Use `/unignorename !nodeid "Long name"`
  to remove it and `/ignorelist names !nodeid [page]` to review the list.
  Rules survive restarts and match new NodeIDs as they announce the same name.
- **Scramble.** Send `/scramble !nodeid` on LegionRF. The selected node silences
  LoRa, Bluetooth and USB data for 60 minutes, then restarts. It sends no reply
  and requires no additional authorization.

[Commands](COMMANDS.md) · [Manual en español](docs/Legion-Spanish-friendly-user-manual.pdf) ·
[English manual](docs/Legion-English-friendly-user-manual.pdf)

---

# Legion 0.6.5 — stable release

Pinned upstream: `v2.8.2.d5f1619`, full commit
`d5f16191ca28b01b5024f590f04a67f25d66f1b1`. Advertised version:
`2.8.2.Legion0.6.5`. The previous 4c89b69 candidate is discarded.

Includes APC S1+S2 and primary-channel broadcast-text antispam. APC starts OFF;
antispam starts OBSERVE. Use `/guard status !nodeid` to query it, `/guard on !nodeid`
to enforce blocking and `/spamlist !nodeid [page]` to inspect quarantines. The
existing 24-hour DAILY report now includes antispam mode and active or simulated
quarantine count. Scramble is reserved for 0.7.0.

The 0.6.5 OTA candidate was installed and its new control commands checked
on RAK3401 hardware. The final action-first `/guard` parser was subsequently
validated in software. S2 RF output, range and energy savings remain unmeasured.
Read [Commands](COMMANDS.md), [APC](APC.md), [Antispam](ANTISPAM.md).

---

# Legion 0.6.1

**Stable release for the RAK3401 1W with RAK13302.** Previous downloads remain available.

The node reports **`2.8.2.Legion0.6.1`**. The release assets include the exact
upstream and Legion build commits in `legion-build.json`.

## New in this release

- **Meshtastic base:** 2.8.2 develop at `c39728e3fb9304fc3b1160ebf14801b3b5f0a213`,
  including the upstream Mesh Beacon channel handling fixes.
- **Individual ignore commands:** `/ignore !nodeid !peerid`,
  `/unignore !nodeid !peerid` and `/ignorelist !nodeid [page]`. Only the selected
  Legion acts; existing ignore entries are preserved.
- **Remote channels:** `/createch !nodeid name psk` creates a secondary channel
  in the first available slot using a Base64 PSK; `/deletech !nodeid name` clears
  a secondary channel without renumbering the others. Primary and LegionRF are
  protected. A successful change sets APC OFF and leaves backup replacement explicit.
- **Component diagnostics:** `/components !nodeid` reports CC310 counters,
  configured radio SPI, bulk transfers and REG1 DC/DC. `/boot` retains reset
  evidence and first boot voltages.
- **Daily reminder:** a brief APC/backup summary on private LegionRF every
  24 hours from boot, with no accumulated backlog or automatic backup replacement.
- **APC — Adaptive Power Control:** `/apc observe|shadow|on|off|status !nodeid`.
  S1 adapts optional position/telemetry relay budgets to battery conditions.
  Protected traffic and reception are preserved; RF output remains nominal.
  Modes are RAM-only and every boot starts **OFF**.
- **Remote traceroute:** `/trace !nodeid !targetid` returns outbound and return
  paths asynchronously, with distinct routing-error and timeout replies.
- **CC310 hashing:** packet SHA-256 and ACK-proof HMAC-SHA256 acceleration,
  retaining compatible digests and software fallback.
- **Boot diagnostics:** `/boot !nodeid` reports reset evidence and first boot
  voltages without flash writes.
- **Backup freshness:** read-only `/backup status !nodeid` identifies outdated
  saved settings. Replacement remains explicit and the rescue format is unchanged.

Existing remote tools, private telemetry, manual rescue, REG1 DC/DC, 8 MHz bulk
SPI, verified preference writes and energy recovery remain included.

## Download and use

- **USB:** `firmware-rak3401-legion-2.8.2.c39728e.uf2`.
- **BLE OTA:** `firmware-rak3401-legion-2.8.2.c39728e-ota.zip`.

Both packages contain the application only. They preserve the **0xE8000–0xEA000**
rescue reserve and do not update the bootloader or SoftDevice. Source, debug
files, build metadata and `SHA256SUMS` are included with the release.

OTA installation from the previous alpha has been confirmed.
Ordinary updates do not require an erase or factory reset.

## Validation status

Command operation, including components and channel creation/deletion, has been
confirmed on hardware. APC OBSERVE, SHADOW and ON have been tested, including
CONSERVE and RESERVE operation with normal channel and private communications.
Energy savings are unmeasured.

[Commands](https://github.com/ethan1980/RAK3401-Legion/blob/main/COMMANDS.md) · [Rescue backup](https://github.com/ethan1980/RAK3401-Legion/blob/main/RECOVERY.md) · [Energy recovery](https://github.com/ethan1980/RAK3401-Legion/blob/main/ENERGY-RECOVERY.md) · [APC](https://github.com/ethan1980/RAK3401-Legion/blob/main/APC.md) · [Changelog](https://github.com/ethan1980/RAK3401-Legion/blob/main/CHANGELOG.md)
