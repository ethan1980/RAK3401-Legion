<p align="center">
  <img src="https://raw.githubusercontent.com/ethan1980/RAK3401-Legion/ce6a7ded2c675c8a0d4417828eb1246c66033afb/assets/rak3401-legion-logo.png" alt="RAK3401 Legion - Unleash your demons" width="700">
</p>

# RAK3401 Legion

<p align="center">
  <strong><a href="README.md">Overview</a> · <a href="COMMANDS.md">Commands</a> · <a href="AUTOMATIC-FEATURES.md">Automatic features</a> · <a href="RECOVERY.md">Rescue backup</a> · <a href="ENERGY-RECOVERY.md">Energy recovery</a> · <a href="APC.md">APC</a> · <a href="RELEASE_NOTES.md">Release notes</a> · <a href="CHANGELOG.md">Changelog</a> · <a href="https://github.com/ethan1980/RAK3401-Legion/releases">Downloads</a> · <a href="LICENSE">License</a></strong>
</p>

Meshtastic firmware for the **RAK3401 1W with RAK13302**.
Current release: **Legion 0.7.3**, based on Meshtastic **v2.8.3.65961e2 Alpha**
at [`65961e2`](https://github.com/meshtastic/firmware/commit/65961e2cd524f1746e855357c1991a9d3f639892).
The node reports **`2.8.3.Legion0.7.3`**.

Legion focuses on this kit's radio operation, energy resilience and private
remote tools. Current consumption and battery-life gains have not been measured.

## What Legion adds

| Feature | What it does | Hardware status |
| --- | --- | --- |
| [Remote node tools](COMMANDS.md#command-reference) | Provides private telemetry, remote traceroute, text messages, scheduled restarts, direct RF peer lists with age, hop/relay reports, passive WATCH, ignore-list management and secondary-channel editing. | Existing commands through 0.7.2 tested on HW; 0.7.3 RF tools pending HW. |
| [Boot and system diagnostics](COMMANDS.md#system-diagnostics) | `/boot` reports startup evidence; `/sys` adds uptime, heap and the current task’s minimum stack margin in bytes. | Boot queries confirmed previously; `/sys` pending HW. |
| [Manual rescue backup](RECOVERY.md) | Saves configuration explicitly and restores it after confirmed essential preference loss; reports whether the backup is current. | Backup commands and manual restoration observed. |
| [APC — Adaptive Power Control](APC.md) | Combines S1 relay budgeting with S2 per-packet RF reductions for eligible third-party relays. | Mode commands checked on hardware; S2 RF output and savings unmeasured. |
| [Antispam](ANTISPAM.md) | Detects primary-channel broadcast-text bursts and temporarily quarantines abusive origins; default OBSERVE. | Commands and modes tested on HW. |
| [Ignore by name](COMMANDS.md#ignore-by-name) | Filters exact advertised long names, including nodes that keep changing their NodeID. Rules persist across restarts. | Command operation confirmed on hardware. |
| [Arm and disarm](COMMANDS.md#arm-and-disarm) | Switches APC and antispam together. `/arm permanent` saves automatic arming across restarts. | Temporary and permanent arming commands tested on HW. |
| [DAILY](COMMANDS.md#daily) | Includes the 24-hour battery balance, MeshHealth and LoRa activity. `/daily` queries the last closed MeshHealth cut. Estimates carry `~`. | Automatic report and manual query tested on HW. |
| [CPU thermal hibernation](AUTOMATIC-FEATURES.md#cpu-thermal-hibernation) | Sleeps at sustained high chip temperature and restarts after cooling. | Tested on HW. |
| [Scramble](COMMANDS.md#scramble) | Silences the selected Legion's LoRa, Bluetooth and USB data for 60 minutes, then restarts it. Reports hibernation entry and exit on LegionRF. | Command and notices tested on HW. |
| [Energy recovery and resilience](ENERGY-RECOVERY.md) | Protects boot, TX and saves at low supply voltage; sleeps and wakes as energy returns. Reports low supply and recovery on LegionRF. | Recovery and notices tested on HW. |
| [CC310 hashing](AUTOMATIC-FEATURES.md#cc310-hashing) | Accelerates packet SHA-256 and ACK-proof HMAC-SHA256, with software fallback. | Hashing and persistence counters tested on HW. New XEdDSA signing acceleration pending HW. |
| [Bulk radio SPI at 8 MHz](AUTOMATIC-FEATURES.md#bulk-radio-spi-at-8-mhz) | Transfers SX1262 buffers in blocks through the nRF52 SPI/EasyDMA path. | Active with 8 MHz bulk transfers. |
| [Flash persistence](AUTOMATIC-FEATURES.md#flash-persistence) | Skips identical saves, verifies temporary writes and removes failed staging files when supply permits. | Tested on HW in Legion 0.7.1, including failed-save cleanup. |
| [Fixed-position warning](AUTOMATIC-FEATURES.md#fixed-position-warning) | Warns on LegionRF after 5 minutes with fixed position enabled and coordinates `0,0`, then every 12 hours until corrected. | Tested on HW in Legion 0.7.1. |
| [REG1 DC/DC](AUTOMATIC-FEATURES.md#reg1-dcdc) | Enables the MCU's efficient regulator after SoftDevice initialization. | Activation and readback confirmed on hardware. |

“Tested” describes observed operation, not complete validation of every condition.
The owner confirmed all Legion 0.7.1 functions tested on HW on 23 November 2026.

The 0.7.2 migration adds upstream CC310 signing acceleration, improved startup
LoRa validation and recovery of interrupted XModem file transfers. The owner confirmed
the new commands, including `/dracarys`, short-name selection, permanent arming and
persistence counters tested on HW on 23 November 2026. The base migration and new
signing path retain separate pending verification.

The 0.7.3 migration preserves upstream radio, queue and CC310 changes, uses C++20,
and adds bounded serial API reads and coordinated 100 ms CC310 session reuse.
Production builds keep INFO, warnings and errors while compiling out DEBUG
traces; development profiling is off. These changes and the six approved design
blocks are pending HW verification in 0.7.3; automated checks are not RF or power measurements.

CC310, bulk SPI, flash persistence, REG1 DC/DC, CPU thermal hibernation and the fixed-position warning are
[automatic features](AUTOMATIC-FEATURES.md): no activation command or app setting
is required.

## Use Legion

[Spanish friendly user manual](docs/Legion-Spanish-friendly-user-manual.pdf) ·
[English friendly user manual](docs/Legion-English-friendly-user-manual.pdf) (PDF).

Download the firmware from [Releases](https://github.com/ethan1980/RAK3401-Legion/releases):
use **UF2 over USB** or the **OTA ZIP with nRF Connect**. Ordinary application updates preserve preferences and do not require an erase or factory reset.
Previous releases remain available for rollback.

For remote tools, configure one private **SECONDARY** channel named exactly
**LegionRF**, with your own random **16- or 32-byte PSK**, and share it with trusted
requesting nodes. Send commands as channel messages, including when connected
directly to the Legion node.

**Command notation:** `!nodeid | shortname` means choose the target's full node
ID **or its actual short name**. Replace those placeholders; do not type `|` or
parentheses. A name such as PSVR is only an example, never part of the command.

```text
/telemetry !nodeid | shortname
/boot !nodeid | shortname
/components !nodeid | shortname
/sys !nodeid | shortname
/hopstats !nodeid | shortname
/relays (!nodeid | shortname) [page]
/watch list !nodeid | shortname
/daily !nodeid | shortname
/position !nodeid | shortname
/listchannels !nodeid | shortname
/apc status !nodeid | shortname
/guard status !nodeid | shortname
/spamlist !nodeid | shortname
```

For example, `/telemetry AZTH` queries a Legion whose short name is AZTH.
See [Commands](COMMANDS.md#node-selection) for complete syntax and examples.

- [Commands](COMMANDS.md): channel setup, command syntax and report fields.
- [Automatic features](AUTOMATIC-FEATURES.md): what CC310, bulk SPI, flash persistence and REG1 DC/DC do, and how to check their status.
- [Rescue backup](RECOVERY.md): backup, freshness and restoration behavior.
- [Energy recovery](ENERGY-RECOVERY.md): voltage measurements, protection thresholds, sleep and automatic wake.
- [APC](APC.md): Adaptive Power Control modes, battery policy and RF diagnostics.
- [Antispam](ANTISPAM.md): spam detection, control commands and quarantine rules.

APC defaults to OFF and antispam to OBSERVE at boot. Use `/arm !nodeid | shortname` for the
current run, `/arm permanent !nodeid | shortname` to save arming across restarts, and
`/disarm !nodeid | shortname` to turn both off and clear the saved preference. APC combines S1
relay admission with S2 RF selection and retains its startup checks and warmup.
The [DAILY](COMMANDS.md#daily) includes battery balance and MeshHealth alongside
APC, antispam and backup.

Use `/ignore name (!nodeid | shortname) "Long name"` to save a name rule on a selected Legion.
`/scramble !nodeid | shortname` silences the selected node for 60 minutes. It can send a
brief entry notice on LegionRF before shutting down the radio and a recovery
notice when it returns.

## Build from source

The repository contains the Legion patches and profile; `upstream.json` pins the
Meshtastic source. Requires Git, Python 3.12, a C++20 compiler and OpenSSL development
headers, plus access to PlatformIO dependencies.

```bash
git clone https://github.com/ethan1980/RAK3401-Legion.git
cd RAK3401-Legion
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
python scripts/build.py --target legion
```

Packages appear in `dist/legion`. `--target baseline` builds the unchanged
`rak3401-1watt` reference. The scripts build and package; they do not flash a node.

CI checks both targets on `release/legion-*` branches before promotion. Only
`main` publishes a release after builds and asset validation succeed.

## The story behind Legion

I'm Ethan (Javier). I joined the Meshtastic world a few years ago with a LILYGO
T-Beam as my first node. A lot has changed since then. After trying different
boards and configurations, and having more than a few battles with the mesh and
its gadgets, I ended up building a RAK3401 1W. It is still my current node, and
the one I have enjoyed using the most.

Even so, it has limitations I want to address. Some reflect the trade-offs of
general-purpose firmware: Meshtastic supports a wide range of boards, variants,
peripherals and use cases, so its development has to balance many different
requirements. I wanted to explore what could be gained by concentrating on one
particular kit and the way I use it.

That is how Legion began: custom firmware for my own RAK3401, built to make my
day-to-day life easier. I have no plans to expand it to other hardware models
or shape its development around every user's needs. Anyone with a RAK3401 is
welcome to try it, experiment and adapt it freely under the project's license.

### Why "Legion"?

The name comes from [Legion](https://en.wikipedia.org/wiki/Legion_%28demons%29),
the collective name given by a multitude of demons in the New Testament account
of the exorcism of the Gerasene demoniac. The image of many demons speaking with
one voice is what inspired the name and the logo. In the Gospel of Mark, Jesus
asks the possessed man his name:

> "What is thy name?"
>
> "My name is Legion: for we are many."
>
> — [Mark 5:9, King James Version](https://www.biblegateway.com/passage/?search=Mark%205%3A9&version=KJV)

To me, the mesh feels like a hive: many independent nodes forming a greater
whole. Inside my RAK3401, I picture the complexity of firmware designed for so
many different boards as a legion of demons, getting between the hardware and
what I want it to do. Legion is my attempt to untangle that complexity, release
those demons and help this particular kit work better.

**Unleash your demons.**

## License and upstream

Legion is based on [Meshtastic firmware](https://github.com/meshtastic/firmware)
and preserves its [GPL-3.0 license](LICENSE). Dependencies retain their licenses.
English is the working language of this repository.

<div align="center" markdown="1">

<img src="https://raw.githubusercontent.com/meshtastic/firmware/develop/.github/meshtastic_logo.png" alt="Meshtastic Logo" width="80"/>
<h1>Meshtastic Firmware</h1>

![Legion release downloads](https://img.shields.io/github/downloads/ethan1980/RAK3401-Legion/total)
[![Legion CI](https://img.shields.io/github/actions/workflow/status/ethan1980/RAK3401-Legion/build.yml?branch=main&label=Legion%20CI&logo=github)](https://github.com/ethan1980/RAK3401-Legion/actions/workflows/build.yml)
[![CLA assistant](https://cla-assistant.io/readme/badge/meshtastic/firmware)](https://cla-assistant.io/meshtastic/firmware)
[![Fiscal Contributors](https://opencollective.com/meshtastic/tiers/badge.svg?label=Fiscal%20Contributors&color=deeppink)](https://opencollective.com/meshtastic/)
[![Vercel](https://img.shields.io/static/v1?label=Powered%20by&message=Vercel&style=flat&logo=vercel&color=000000)](https://vercel.com?utm_source=meshtastic&utm_campaign=oss)
[![MemBrowse](https://membrowse.com/badge.svg)](https://membrowse.com/public/meshtastic/firmware)

<a href="https://trendshift.io/repositories/5524" target="_blank"><img src="https://trendshift.io/api/badge/repositories/5524" alt="meshtastic%2Ffirmware | Trendshift" style="width: 250px; height: 55px;" width="250" height="55"/></a>

</div>

<div align="center">
	<a href="https://meshtastic.org">Website</a>
	-
	<a href="https://meshtastic.org/docs/">Documentation</a>
</div>

## Credits

<table>
  <tr>
    <td align="center" width="120">
      <a href="https://github.com/EA2OY/NavaTastic"><img src="assets/credits/navatastic-navarra.png" alt="NavaTastic — map of Navarra" width="88"></a><br>
      <strong><a href="https://github.com/EA2OY/NavaTastic">NavaTastic</a></strong>
    </td>
    <td>The resilience system was inspired by the work of NavaTastic.</td>
  </tr>
  <tr>
    <td align="center" width="120">
      <a href="https://github.com/derpyspike/jentastic"><img src="assets/credits/jentastic-cat.png" alt="Jentastic — cat mascot" width="88"></a><br>
      <strong><a href="https://github.com/derpyspike/jentastic">Jentastic</a></strong>
    </td>
    <td>The command system was inspired by the multiplatform firmware and advanced administrative management of Nexus/Jentastic.</td>
  </tr>
</table>
