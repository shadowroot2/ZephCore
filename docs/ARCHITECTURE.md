# ZephCore Architecture Guide

ShadoW overlay: [custom features and settings migration](SHADOW_FEATURES.md).
Repeater GPS default follows the author (48 hours); board-specific SOS/Fall, charge indication
and repeater-bridge additions are described there. The radio/SDK architecture
below follows the author release.

> Comprehensive developer reference for the ZephCore codebase — a Zephyr RTOS port of the Arduino MeshCore LoRa mesh networking firmware.
> For the system view (layers, rules, threading, upstream policy) start with [DESIGN.md](DESIGN.md); decisions are in [adr/](adr/README.md).

---

## Table of Contents

1. [Project Overview](#1-project-overview)
2. [Directory Structure](#2-directory-structure)
3. [Layer Architecture](#3-layer-architecture)
4. [Core Mesh Engine](#4-core-mesh-engine)
5. [Radio Subsystem](#5-radio-subsystem)
6. [Application Layer](#6-application-layer)
7. [Hardware Adapters](#7-hardware-adapters)
8. [UI Subsystem](#8-ui-subsystem)
9. [Build System](#9-build-system)
10. [Board Matrix](#10-board-matrix)
11. [Packet Format Reference](#11-packet-format-reference)
12. [BLE Protocol Reference](#12-ble-protocol-reference)
13. [Data Storage](#13-data-storage)
14. [Key Call Flows](#14-key-call-flows)
15. [Watchdogs and Recovery Mechanisms](#15-watchdogs-and-recovery-mechanisms)

---

## 1. Project Overview

ZephCore is a LoRa mesh networking firmware running on Zephyr RTOS. It supports five device roles:

- **Companion**: BLE-connected device paired with a phone app. Full contact/channel/message management.
- **Repeater**: Autonomous headless relay node. CLI administration via authenticated mesh connections or serial UART.
- **Room Server**: Headless store-and-forward shared message room (BBS). Reuses the repeater's ACL/region/CLI; pushes new posts to logged-in clients (per-client sync cursor + ACK).
- **Observer** (ESP32): Listen-only node that publishes received LoRa packets to MQTT over WiFi.
- **KISS modem**: Raw LoRa packets to and from a host over serial (upstream's `kiss_modem`).

Supported hardware: nRF52840, nRF54L15, nRF54LM20A, ESP32 (classic PICO-D4 and C3/C6/S3), EFR32MG24, and STM32WL (LoRa-E5). Radios: SX126x family (SX1261/62/68, LLCC68, STM32WL sub-GHz), LR1110, SX127x (SX1272/76/78, loramac-node backend), and LR2021 (validated on the MeshTracker X1). A native Linux port runs the full stack on SBCs (Femtofox, Raspberry Pi) via Zephyr `native_sim` — see `LINUX_NATIVE.md`.

### Upstream Relationship

ZephCore is a port of [Arduino MeshCore](https://github.com/meshcore-dev/MeshCore). The core mesh protocol (Mesh.cpp, Dispatcher.cpp, Packet.cpp, Identity.cpp, Utils.cpp) is shared code. Adapters (`adapters/`) bridge MeshCore's HAL interfaces to Zephyr APIs. Binary file formats (prefs, contacts, channels) are byte-compatible with Arduino MeshCore.

---

## 2. Directory Structure

```
zephcore/
├── src/                    # Core mesh engine (shared with Arduino MeshCore)
│   ├── Mesh.cpp            # Routing protocol: flood, direct, dedup, adverts
│   ├── Dispatcher.cpp      # Packet queue, radio scheduling, CAD, duty cycle
│   ├── Packet.cpp          # Packet serialization, hash, wire format
│   ├── Identity.cpp        # Ed25519 key management, ECDH shared secrets
│   ├── Utils.cpp           # AES-ECB encrypt, HMAC-SHA256, MAC
│   ├── ContentionTracker.cpp        # Adaptive contention window (EMA, backoff)
│   ├── StaticPoolPacketManager.cpp  # Fixed-size packet pool (CONFIG_ZEPHCORE_PACKET_POOL_SIZE, 32 default)
│   ├── main_companion.cpp  # Companion mode entry point + event loop
│   ├── main_repeater.cpp   # Repeater entry point: its mesh object + ServerRole
│   ├── main_room_server.cpp # Room server entry point: its mesh object + ServerRole
│   ├── server_main_common.{h,cpp} # Both server roles: USB CLI, event loop, boot
│   └── mesh_events.h       # Event bits shared by every role's loop
│
├── include/mesh/           # Core interfaces (shared with Arduino MeshCore)
│   ├── Mesh.h, Dispatcher.h, Packet.h, Identity.h, Utils.h
│   ├── MeshCore.h          # Constants: key sizes, packet limits
│   ├── Radio.h             # Abstract radio interface
│   ├── Board.h, Clock.h, RNG.h, RTC.h  # HAL interfaces
│   ├── ContentionTracker.h # Adaptive contention window state
│   ├── SimpleMeshTables.h  # Hash-based packet deduplication
│   └── StaticPoolPacketManager.h  # Fixed pool allocator
│
├── adapters/               # Zephyr HAL implementations
│   ├── radio/              # LoRa radio drivers
│   │   ├── LoRaRadio.cpp/h        # The one radio adapter: TX/RX state machine, noise floor, CAD, hygiene
│   │   ├── LoRaRadioOps.h         # Per-family ops table (driver extension functions)
│   │   ├── radio_ops_<family>.cpp # sx126x / sx127x / lr1110 / lr2021 tables (one linked per build)
│   │   ├── CadController.*        # Adaptive CAD controller (host-tested)
│   │   ├── NoiseFloorEstimator.h  # Noise-floor EMA (host-tested)
│   │   └── radio_common.h, radio_tuning.h  # Shared constants
│   ├── ble/ZephyrBLE.cpp/h        # BLE NUS service, pairing, TX congestion
│   ├── board/ZephyrBoard.cpp/h    # Battery ADC, LEDs, reboot, bootloader, pwrmgt reasons
│   ├── board/zephyr_poweroff.c/h  # The one power-off path + shutdown-reason marker
│   ├── clock/                     # Millisecond uptime + software RTC + I2C RTC discovery
│   ├── datastore/ZephyrDataStore.cpp/h  # LittleFS persistence
│   ├── gps/ZephyrGPSManager.cpp/h      # GNSS state machine, fix validation, public API
│   ├── gps/gps_power.cpp, gps_module_cfg.cpp, gps_internal.h  # module power; module configuration + diag
│   ├── mqtt/ZephyrMQTTPublisher.c/h    # MQTT packet publisher (observer / uplink)
│   ├── mqtt/uplink_creds.h             # WiFi/MQTT/location credentials struct (persisted by app/observer_creds)
│   ├── ota/wifi_ota.c/h           # WiFi SoftAP + HTTP firmware upload (ESP32 repeaters)
│   ├── ota/ble_ota.c/h            # MCUmgr SMP over BLE firmware upload (ESP32 companions)
│   ├── rng/ZephyrRNG.cpp/h        # Hardware CSPRNG with PRNG fallback
│   ├── sensors/                   # ZephyrSensorManager (upstream SensorManager) over the I2C env sensors + power monitors
│   ├── transport/                 # TCP companion (native Linux) + serial companion (STM32WL)
│   ├── usb/                       # USB CDC for companion + repeater
│   └── wifi/ZephyrWiFiStation.c/h # WiFi station client (ESP32)
│
├── app/                    # Application layer
│   ├── CompanionMesh.cpp/h       # Phone-connected companion logic
│   ├── CompanionProtocol.h       # Companion protocol opcodes and codes
│   ├── CompanionCLI.h            # Companion side of CommonCLI
│   ├── VContact.cpp              # Loopback admin contact (CompanionMesh members)
│   ├── RepeaterMesh.cpp/h        # Autonomous repeater logic
│   ├── RepeaterUplink.cpp        # Repeater WiFi+MQTT uplink (ESP32)
│   ├── RepeaterDataStore.cpp/h   # Repeater-specific persistence paths
│   ├── RoomServerMesh.cpp/h      # Store-and-forward room server (BBS)
│   ├── ObserverMesh.cpp/h        # Listen-only WiFi+MQTT observer (ESP32)
│   ├── main_observer.cpp, observer_creds.cpp/h
│   └── KissModem.cpp/h           # KISS TNC + SetHardware extensions (upstream verbatim)
│
├── helpers/                # Shared utilities
│   ├── compat/                   # Arduino Stream/SHA256/FILESYSTEM over Zephyr, for upstream-verbatim code
│   ├── BaseChatMesh.cpp/h        # Contact/channel/message base class
│   ├── CommonCLI.cpp/h           # Serial/mesh CLI command processor
│   ├── MeshTimeSync.cpp/h        # Mesh clock-consensus estimator (§4.9)
│   ├── AdvertDataHelpers.cpp/h   # Advertisement wire format encoder/decoder
│   ├── ClientACL.cpp/h           # Authenticated client management
│   ├── TransportKeyStore.cpp/h   # Region transport key cache
│   ├── RegionMap.cpp/h           # Region-based flood filtering
│   ├── ContactInfo.h, ChannelDetails.h, NodePrefs.h  # Data structures
│   ├── RateLimiter.h, IdentityStore.h, StatsFormatHelper.h
│   ├── tz_offset.h               # Display timezone: quarter-hour checks, minutes, CLI/UI text (C and C++)
│   ├── battery_curve.c/h, fatal_reboot.c, oled_power.c/h
│   ├── ui/                       # Shared UI plumbing: display, buzzer, multi-tap input, Doom
│   ├── ui-button/                # Single-button page UI (pages, task)
│   └── ui-joystick/              # 5-way joystick UI (Wio Tracker L1)
│
├── boards/                 # Board definitions
│   ├── common/             # Shared configs, DTS includes, partition layouts
│   ├── nrf52840/           # RAK4631, T1000-E, ThinkNode M1/M3/M6, T-Echo, T114, ...
│   ├── nrf54l/             # XIAO nRF54L15, Seeed LR2021 EVK (nRF54L15 and nRF54LM20A), ME25LS02
│   ├── esp32/              # XIAO C3/C6/S3, Heltec V3/V4.x, Station G2, T-Beam, ...
│   ├── mg24/               # XIAO MG24
│   ├── stm32wl/            # Seeed LoRa-E5 mini
│   └── linux_native/       # native_sim presets (Femtofox, RAK6421) — see LINUX_NATIVE.md
│
├── patches/                # Zephyr tree modifications
│   ├── zephyr/             # Unified diffs (SX126x extensions, GNSS, native Linux, ...)
│   └── zephyr-new/         # New files (LR11xx/LR20xx drivers, native Linux SPI/GPIO, DTS bindings)
│
├── lib/monocypher/         # Vendored crypto library (Ed25519/X25519)
├── tools/                  # Formatter (flash erase) + LR1110 firmware updater
├── CMakeLists.txt          # Build orchestration
├── Kconfig                 # All ZephCore configuration options
├── Kconfig.psram           # ESP32 PSRAM auto-enable from devicetree
├── prj.conf                # Base project config
├── sysbuild.conf           # Forces MCUboot when --sysbuild is used
└── west.yml                # West manifest (Zephyr version pin)
```

---

## 3. Layer Architecture

```
┌─────────────────────────────────────────────────┐
│  Phone App (BLE NUS / USB CDC / TCP / UART)     │  External
│  or Serial CLI (USB CDC / PTY)                  │
├─────────────────────────────────────────────────┤
│  CompanionMesh / RepeaterMesh /                 │  App Layer
│  RoomServerMesh / ObserverMesh                  │
│    ├── BaseChatMesh (contacts, channels, msgs)  │
│    ├── CommonCLI (command processor)            │
│    ├── ClientACL, RegionMap, TransportKeyStore  │
│    └── UI (display, buzzer, buttons)            │
├─────────────────────────────────────────────────┤
│  mesh::Mesh                                     │  Routing
│    ├── Flood routing (path hash accumulation)   │
│    ├── Direct routing (source-routed paths)     │
│    ├── Packet dedup (SimpleMeshTables)          │
│    └── Advert / ACK / Trace / Group dispatch    │
├─────────────────────────────────────────────────┤
│  mesh::Dispatcher                               │  Scheduling
│    ├── TX/RX queue management                   │
│    ├── CAD (channel activity detection)         │
│    ├── Duty cycle enforcement (EU ETSI)         │
│    ├── RX delay (score-based prioritization)    │
│    └── Maintenance (noise floor, image cal)     │
├─────────────────────────────────────────────────┤
│  LoRaRadio + kLoRaRadioOps (one per build)      │  Radio HAL
│    ├── sx126x ──► Zephyr SX126x (0003, 0021)    │
│    ├── sx127x ──► loramac-node backend          │
│    ├── lr1110 ──► our LR11xx driver + LBM SDK   │
│    └── lr2021 ──► our LR20xx driver + SDK       │
├─────────────────────────────────────────────────┤
│  Zephyr RTOS (kernel, drivers, BLE, FS, USB)    │  Platform
└─────────────────────────────────────────────────┘
```

---

## 4. Core Mesh Engine

### 4.1 Packet Lifecycle

1. **Allocation**: `StaticPoolPacketManager::allocNew()` — fixed pool of `Packet` objects (no heap; 32, or 48 on the forwarder), shared by every manager; each manager (one per Dispatcher) owns its send queue
2. **Creation**: `Mesh::createDatagram()`, `createAdvert()`, `createAck()`, etc.
3. **Queuing**: `Dispatcher::sendPacket()` → `PacketManager::queueOutbound()` with priority + scheduled time
4. **Transmission**: `Dispatcher::checkSend()` → CAD check → serialize → `radio->startSendRaw()`. Due packets go
   lowest priority number first, oldest first among equals; a packet refused by LBT or held at the final RX gate goes
   back with `PacketManager::requeueOutbound()`, at the front, so it keeps its place among equal priorities
5. **Release**: `PacketManager::free()` after TX complete or processing done

### 4.2 Packet Structure

```
Wire format:
  [header: 1B] [transport_codes: 0 or 4B] [path_len: 1B] [path: variable] [payload: variable]

Header byte:
  Bits 0-1: Route type (0=transport_flood, 1=flood, 2=direct, 3=transport_direct)
  Bits 2-5: Payload type (0=REQ .. 15=RAW_CUSTOM)
  Bits 6-7: Version (0=v1)

Path_len byte:
  Bits 0-5: Hash count (0-63 hops)
  Bits 6-7: Hash size mode (0=1B, 1=2B, 2=3B, 3=reserved)
```

### 4.3 Payload Types

| Type | Value | Description |
|------|-------|-------------|
| REQ | 0x00 | Encrypted request to peer |
| RESPONSE | 0x01 | Encrypted response from peer |
| TXT_MSG | 0x02 | Encrypted text message |
| ACK | 0x03 | 4-byte CRC acknowledgment |
| ADVERT | 0x04 | Signed identity advertisement |
| GRP_TXT | 0x05 | Group channel text message |
| GRP_DATA | 0x06 | Group channel data |
| ANON_REQ | 0x07 | Anonymous request (includes full pubkey) |
| PATH | 0x08 | Path return (source route exchange) |
| TRACE | 0x09 | Trace route |
| MULTIPART | 0x0A | Multi-ACK container |
| CONTROL | 0x0B | Control data (zero-hop) |
| RAW_CUSTOM | 0x0F | Raw custom data |

### 4.4 Routing

**Flood routing**: Packet has no destination path. Each relay node appends its identity hash to `path[]` and retransmits. Priority decreases with hop count. `allowPacketForward()` is the gatekeeper.

**Direct routing**: Packet carries a source-routed `path[]`. Each relay node checks if the first path hash matches its own identity, removes itself, and forwards. Path is built from previous flood packets' accumulated hashes. Every forwarded direct packet, ACKs included (upstream 1.18.0), waits `getDirectRetransmitDelay()`; extra multi-ACKs and the final ACK are 300 ms apart.

**Deduplication**: `SimpleMeshTables` maintains a circular buffer of 160 packet hashes (8 bytes each, SHA-256 truncated); ACKs are deduped through the same packet-hash path. `wasSeen()` is a pure query; call sites insert explicitly via `markSeen()` to prevent duplicate processing and retransmission.

**Twin guard** (repeater and forwarder, `twin.guard`, default on; ADR 0014): the LoRa payload CRC lets some errors in the last two payload bytes through, and a changed payload is a new hash, so a damaged copy would be flooded again. `helpers/TwinGuard` keeps the last 16 forwarded flood payloads; `RepeaterMesh::allowPacketForward()` does not forward an encrypted-type flood (REQ, RESPONSE, TXT_MSG, GRP_TXT, GRP_DATA, ANON_REQ, PATH) that has the same type and length as one forwarded in the last 60 s, differs from it in 1-24 bits, and whose forwarded version was received at least twice on paths without this node (counted in `filterRecvFloodPacket()`, before the duplicate table). The twin is still marked seen and handled locally. About 3 KB of RAM, repeater and forwarder builds only; it lives in `RepeaterShared`, so a forwarder's two sides share one guard and one count. `get twin.guard` counts refusals; packet-logging builds print a `TWIN` line for each.

### 4.5 Dispatcher Scheduling

The Dispatcher runs a tight loop:

```
loop():
  1. Check if current TX is complete → release packet, record airtime
  2. checkRecv(): Drain radio RX ring buffer
     - Parse raw bytes into Packet
     - Process immediately (no inbound queue / score-based RX delay: the
       adaptive contention window replaces upstream's rxdelay)
  4. checkSend(): Check outbound queue
     - Busy: if `isReceiving()` is true or the radio is not ready, or the
            driver's LBT refuses, wait for the reception to end
            (`Radio::getRxEndSeq()` moves on every packet or RX error), then
            a random backoff from that moment (`getLastRxEndMillis()`, the
            stamp taken in the RX callback; `mesh/LbtBackoff.h`: whole slots
            of one LBT CAD + turnaround, fixed window of 10 slots, 120 ms at
            SF7/62.5; it does not widen with refusals). The
            backoff drawn at the hold is the fallback when no reception
            ends. Nothing transmits before the retry time. After 10 s (or 3
            max-length packets) of `isReceiving()` with no reception ending,
            call `_radio->recoverRxState()` (cancel + restart, clears IRQ +
            latch + grace timestamp) and try the transmit, which still has to
            pass the final gate and the driver's LBT CAD: a CAD busy is never
            transmitted over.
     - Duty cycle: if the budget is short, wake when it has refilled (admin packets exempt)
     - Final `isReceiving()` check right before TX (closes timing gap)
     - Serialize and transmit
```

**Duty Cycle**: a budget of transmit time that holds at most one hour's allowance and refills at the duty percentage (exactly, at any loop rate). Default 50% (`af 1`); `zcDutyCyclePercent()` turns the airtime factor (0-9, every setter and the loader) into a whole percent, never 0. A transmit needs half a maximum packet's airtime in the budget. Admin packets (REQ, RESPONSE, ANON_REQ, CONTROL) are exempt. A busy deferral holds every transmit until its retry time (`tx_hold`); the hold ends when that time is reached.

### 4.6 Maintenance Loop

Called every ~5 seconds from the main event loop:

1. **Noise floor calibration**: EMA with alpha=1/8, jitter, threshold filtering, warmup
2. **RX mode watchdog**: Flags error if radio stuck outside RX for >8 seconds
3. **AGC reset** (`agcIdleMaintenance()`): warm sleep + recalibration, **SX126x only** — gated on `hwNeedsAgcReset()`, which only that family declares. Semtech prescribe it for a jammed AGC on the SX126x; neither the LR11xx UM nor the LR2021 DS describes such a fault, and running it there cost packets (T1000-E, 2026-08-24: 7.4% miss rate in the 60 s after a fire vs 0.6% elsewhere). Triggered by long silence **and** corroborating evidence — a frozen noise-floor reading — never by silence alone, which is a normal condition rather than a fault.
4. **Image-calibration drift** (`imageCalMaintenance()`): unrelated to the AGC despite the shared hook — LR11xx/LR2021 only, where the datasheets give a temperature threshold. Temperature is read from the **board** (`Board::getMCUTemperature()`), never from the radio; only the delta matters and the die sensor tracks the same ambient without costing the radio an SPI command. Polled hourly, deferred after TX so PA self-heating is not read as ambient drift, and confirmed by a second reading before recalibrating.

### 4.7 Contention Window

Replaces Arduino MeshCore's static `txdelay`/`rxdelay` (ADR 0007). Every forward and every retry after a busy CAD waits one draw from the same LBT slot window, counted from the end of a reception; the window grows with the measured contention.

**Contention estimate**

`ContentionTracker` measures observed duplicates per retransmitted packet using a **24-entry ring buffer** (sized for ~50-neighbor hilltop topologies with multiple concurrent in-flight floods). Each entry tracks a packet (FNV-1a hash) and counts the dupes heard within a 10-second window; when the window closes the count is folded into an EMA with alpha = 1/8. The EMA is trusted after 4 samples and decays 1/8 per 5 s after 5 minutes without traffic. A heard duplicate only counts: it does not move a pending TX (the per-dupe reactive backoff was retired in 1.18.3). The joystick UI also reads per-packet dupe counts ("heard a repeat?").

**LBT slot window**

`lbtBackoffSlots(est)` (`include/mesh/LbtBackoff.h`): `2·est + 2` slots, clamped to 10..64, and 10 before warmup. A slot is about one CAD plus the RX→TX turnaround (`getLbtSlotMs()`, 12 ms at SF7/62.5 kHz). `Mesh::getCADFailRetryDelay()` draws a whole number of slots in the window (devdocs LLD 02 §18-§21).

**Forwards**

Flood and direct forwards (repeater, room server, companion off-grid repeat) wait `Mesh::computeForwardDelay()`: one slot draw less the time since the reception ended (`Dispatcher::msSinceRxEnd()`), at least 1 ms. Then CAD: clear → transmit; busy → wait for that reception to end and draw again from its end (ADR 0006). A repeater's discover response is the exception: it waits upstream's `4 × rand(0, 2.5 airtimes)`, since every repeater in range answers the same request.

**Initial-Flood Jitter (companion-only)**

Companions spread their originated floods with `getInitialFloodJitter()`, a fixed `20..150 ms`. `Mesh::passivelyTrackFloods()` stays false on every role, so a companion's estimate only warms from what it forwards in off-grid repeat. Repeaters keep an initial jitter of 0.

**CLI**

- `get txdelay` — `slots (est=<EMA> win=<slots>)`.
- `txdelay`, `rxdelay`, `direct.txdelay` — accepted for prefs compatibility but ignored at runtime.

**ContentionTracker Resource Usage**

~310 bytes RAM (24-entry ring buffer × 12 B/entry + state). FNV-1a packet hash, 10-second observation window, EMA with alpha = 1/8.

### 4.8 Encryption

- **Peer-to-peer**: ECDH shared secret (Curve25519) → AES-128-ECB encrypt → 2-byte HMAC-SHA256 MAC. A PATH, REQ, RESPONSE or TXT_MSG addressed to this node that no peer with its source hash accepts counts against that hash; after 4 in a 5-minute window, datagrams with that source hash are not decrypted until the window ends (they are forwarded as if not ours). Every role (`MacFailThrottle`, `Mesh::onRecvPacket`); a forwarder's two sides spend one budget (`Mesh::macFails()`, side a's)
- **Group channels**: SHA-256 of channel name → AES key
- **Advertisements**: Ed25519 signature over (pubkey + timestamp + app_data). `Identity::verify` refuses public keys of small order (order 1, 2, 4 or 8, the all-zero key among them): Monocypher's cofactored check would otherwise accept an all-zero signature under them for any message. Such keys also give an all-zero ECDH secret, so they are refused as peers: an ANON_REQ from one is dropped like a bad MAC, and the companion's add/update-contact and anon-request commands, `setperm` and the KISS key exchange reject them (`Identity::isSmallOrder`)
- **ACKs**: SHA-256(shared_secret + packet_hash) truncated to 4 bytes

### 4.9 Mesh Time Sync (Clock Consensus)

ZephCore-only divergence from Arduino MeshCore (like the Adaptive Contention Window). A node senses its own clock error from the Ed25519-signed timestamps in other nodes' adverts and — **opt-in, default off** (`meshtimesync on`) — corrects it automatically. There is no trusted reference clock on a mesh, so this is a *consensus estimation* problem: the node assumes the majority of tenured advert senders within 3 flood hops is right. User-facing doc: `MESHTIMESYNC.md` at the repo root.

**Module**: `helpers/MeshTimeSync.{h,cpp}` — role-agnostic estimator, owns no clock. Each role feeds it verified adverts (`onAdvertHeard`), calls `tick()` periodically (15-min pacing internal), and applies STEP verdicts under its own policy.

**Sample table** (per-sender, `CONFIG_ZEPHCORE_TIMESYNC_TABLE_SIZE` slots: 32 default, 16 on RAM-bound companions; 24 B/slot):
- 8-byte pubkey prefix — a security floor, not a tuning knob (shorter prefixes are grindable: an attacker could collide a tenured voter's prefix and reset its tenure with validly-signed adverts).
- Latest advert timestamp (= the vote, per-sender monotonic — replays and flood dupes are inert) + arrival **uptime**. Skew is recomputed at evaluate time from the uptime anchor, so the node's own steps never stale stored samples.
- Tenure tracking: first-heard uptime, advert count. Eligibility = heard ≥ 1 h, ≥ 2 adverts, latest sample ≤ 5 days old (bridges the 47 h flood-advert cadence).
- Self-consistency: consecutive samples must satisfy `|Δadvert_ts − Δuptime| ≤ 45 s + 150 ppm × Δuptime`; violation (sender rebooted/corrected/lying) resets that sender's tenure.
- **Hop-priority admission** (hop cap 3): a new sender may only displace a young entry farther (higher hop) than it; mature entries are protected unless silent > 24 h. Naive LRU churned hub nodes to zero eligible voters in simulation.

**Consensus**: Marzullo interval intersection over eligible votes, each `[skew − r, skew + r]` with `r = 150 s + 15 s × hop` (the 150 s base covers the real fleet's good-clock scatter, not just RF delay). No absolute outlier thresholds against the local clock — clustering does the rejection, so an epoch-reset clock still finds the true cluster. Stepping requires `CONFIG_ZEPHCORE_TIMESYNC_QUORUM` (default 6, floor 3, build-time security knob) eligible senders AND a strict majority inside the intersection; otherwise abstain.

**Correction policy** (priority: GPS / manual set > mesh consensus):
- Any clock set — GPS fix **or** manual set (`time`, `clock sync`, app time set) — arms the same **7-day suppression** of all stepping, bootstrap included, plus drift-envelope pedigree (`noteGPSSync` and `noteManualSync` are identical). A live GPS re-arms it on every fix (so a repeater's 48 h duty cycle keeps GPS owning the clock); a GPS that cannot fix (indoors, dead antenna) becomes mesh-correctable once 7 days pass without a fix. Sensing always continues; a suppressed node shows `hold (suppressed)` in the dry-run.
- Step trigger 10 min, dead band 5 min, step capped **±1 h**, one step per **6 h**, logged loudly. Production contains coherent wrong-time islands (+28 h × 63 repeaters at analysis time); the cap bounds capture drag to 4 h/day.
- **Drift-envelope gate**: with a trusted sync + continuous uptime since (pedigree, RAM-only), corrections beyond `elapsed × 300 ppm + 10 min` are physically impossible for a crystal — refused regardless of quorum.
- **Bootstrap**: local time < firmware build epoch (`FIRMWARE_BUILD_EPOCH`, CMake-injected) is provably wrong → any 3 agreeing senders, step to the cluster's **low edge** (midpoint − 150 s; undershoot so later refinement is always forward = monotonicity-safe).

**Per-role step policy** (policy lives in the role, not the estimator):
| Role | Policy | Why |
|---|---|---|
| Repeater | bidirectional | clock not load-bearing: forwarding/dedup/remote-admin run on `millis()`/hashes; a backward verdict is slewed by the clock (ADR 0013), so nothing is muted |
| Observer | bidirectional | clock only stamps observations — exactly what this fixes |
| Room server | forward-only | post timestamps feed client `sync_since` ordering |
| Companion | forward-only | own clock stamps outgoing DMs; peers hold per-sender replay high-water marks |

**Step application**: the shared policy (suppression/pedigree checks inside `evaluateNow`, forward-only skip, uint32-overflow guard, set clock, one `zephcore_rtc_save` per step — never per evaluation) lives in `MeshTimeSync::runTick()`; when it returns true, the role shifts its wall-clock-anchored bookkeeping by `lastStepDelta()` — repeater: neighbor `heard_timestamp`s and ACL `last_activity`, forward steps only (a backward one is slewed, the clock does not jump); room server: ACL + login limiter.

All policy timers (6 h rate limit, 7-day suppression, tenure, sample age) anchor on **uptime, never wall clock** — otherwise the very steps they govern would distort them.

**CLI**: `meshtimesync [on|off]`; bare `meshtimesync` → state + live dry-run (eligible count, votes for/against, skew/radius, would-be verdict) + per-sender evidence table (full table over local USB; remote admin replies are summary-truncated to fit the packet). Sensing always runs, so the dry-run works before enabling.

**Accepted limits**: a coordinated same-offset majority around a node captures it (no consensus survives that — Bitcoin timejacking lesson; mitigations: default-off, manual override, caps); sub-quorum islands abstain forever (bootstrap still heals dead clocks with 3 senders).

---

## 5. Radio Subsystem

### 5.1 Class Hierarchy

```
mesh::Radio (abstract interface)
  └── LoRaRadio (final: state machine, ring buffer, noise floor, CAD, hygiene)
        uses kLoRaRadioOps, the family's const table of driver extension
        functions (LoRaRadioOps.h), one linked per build:
          radio_ops_sx126x.cpp → Zephyr native SX126x driver on lora_radio.c
                                 + lora_radio_zc.c + sx126x_zc.c + sx126x_ext.h
          radio_ops_sx127x.cpp → Zephyr loramac-node backend (all entries NULL)
          radio_ops_lr1110.cpp → our lr11xx_lora.c driver on lora_radio.c
                                 + lora_radio_zc.c + lr11xx_lora.h
          radio_ops_lr2021.cpp → our lr20xx_lora.c driver on lora_radio.c
                                 + lora_radio_zc.c + lr20xx_lora.h
```

Compile-time selection via the `CONFIG_ZEPHCORE_RADIO_NATIVE` / `_LR1110` / `_LR2021` / `_SX127X` Kconfig options, resolved in `RadioIncludes.h`. The native SX126x path is the default and covers SX1261/62/68, LLCC68, and the STM32WL integrated sub-GHz radio.

The three native radios run on upstream's shared operation handling, `drivers/lora/native/common/lora_radio.c` (ADR 0016): one
mutex and one operation in flight (`LORA_RADIO_OP_*`), interrupt work dispatched by the operation, the radio woken
when an operation claims it and put to rest when it ends. Patch `0021` adds the hooks ZephCore needs (its own
interrupt work queue per radio, exported op primitives, a CAD op slot, microsecond duty-cycle periods, RX re-armed
before the callback, failed receptions delivered). The ZephCore operations live beside it in
`common/lora_radio_zc.c` (`patches/zephyr-new`, built by `0021`): a transmit or CAD takes the radio from a running
reception and can hand it back (`rx_resume`); `recv_async` / `recv_duty_cycle_async` on a running reception only
take the callback or re-arm in place; cancel ends any reception; the RX-busy gate and the CAD probe. Each radio
supplies a `struct lora_radio_zc_ops` (interrupt bits, IRQ peek/clear, CAD start/stop/arm, timing) and two policy
flags: `dc_no_poll` (no bus access in a duty cycle, LR11xx and LR20xx) and `busy_when_contended` (SX126x); a chip that
can CAD and then transmit by itself adds `cad_tx_start` (LR20xx CAD_LBT, §5.5.1). The driver data
starts with `struct lora_radio_data` then `struct lora_radio_zc` (`BUILD_ASSERT` in each driver). The SX126x
(`0003` chip code, `sx126x_zc.c` for its ops and parked-RX watchdog) and since 2026-11-30 the LR11xx
(`lr11xx_lora.c`) and the LR20xx (`lr20xx_lora.c`) run on it.

The three native drivers share `zc_lora_timing.h`: the true LoRa bandwidths (`zc_lora_bw_hz()`), the LDRO rule (`zc_lora_ldro()`, symbol time over 16.38 ms; both ends of a link must agree on it), and the RX-busy bounds. Packet SNR reaches `LoRaRadio` in quarter dB from all three native drivers (`last_snr_x4` in the ops table); the SX127x backend reports whole dB. A radio bandwidth is accepted only when `zcRadioBwValid()` (`NodePrefs.h`) knows it as a LoRa bandwidth of the build's radio; every setter and prefs loader uses that one test.

### 5.2 LoRaRadio State Machine

**TX Flow** (LBT — current default; `cad.mode == LORA_CAD_MODE_LBT` is set unconditionally in `buildModemConfig`):
1. `startSendRaw()` → `isReceiving()` final gate → `_tx_active = 1` → **skip** `hwCancelReceive()` and leave `_in_recv_mode = 1` so the driver sees state == RX → `configureTx()` → async send.
2. SX126x `send_async` (`sx126x_zc.c`) claims the radio from rest or from the running reception, which it remembers in `rx_resume`. The LBT branch stops the reception (standby), runs the CAD as `LORA_RADIO_OP_CAD` and waits for the verdict. On CAD-busy or a failed CAD the radio goes back to that reception (`lora_radio_rx_restart()`) before `-EBUSY` returns; from rest it goes back to sleep. C++ failure path calls `startReceive()`, which the driver's `recv_async` short-circuits when a reception is already running.
3. On TX success: `_in_recv_mode = 0`, TX wait thread blocks on semaphore (5 s timeout).
4. On DIO1 `TX_DONE` interrupt → signal raised → restart RX → update stats.
5. Every attempt is counted for `get lbt.stats`: CAD clear (TX started), CAD busy, other driver error, or refused before
   the driver (not ready, receiving, previous TX winding down). A busy verdict arms a one-max-packet window in which
   the next reception (good or CRC error) counts as `rx`, evidence the channel really was busy. `getLbtSlotMs()` is the
   dispatcher's backoff slot: one LBT CAD + 3 ms turnaround (4 symbols by default, 12 ms at SF7/62.5 kHz; the CAD
   length is `lbtCadSymbolsFor()`, capped so 8 preamble symbols survive it, and `set lbt.cadsym 4|8|16` in LBT-logging
   builds, LLD 03 §20). With `lbt_logging.conf`
   every attempt and hold-back is also printed as one `LBT ...` line (`formatLastTxAttempt()` →
   `Dispatcher::logTxAttempt()` → `packet_log_lbt()`), alongside the packet lines. On SX126x a busy line also carries
   the RX status latched just before the CAD and the age of the last preamble that gave no header, and each such
   preamble gets an `fpre` line (`sx126x_lbt_rx_evidence()`, which reads foreign-sync-word evidence; LLD 03 §19).
   Lines with a packet carry `q=` (ms since it was first queued) and `d=` (the jitter it was queued with), the per-hop
   delay; `Dispatcher::stampQueued()` keeps them in two `Packet` fields that exist only in LBT-logging builds.
   Every line ends with the send queue's state: `qn=` packets queued (not the one on the line), `qa=` ms since the
   oldest was first queued, `free=` unused pool slots, `pfail=` allocations since boot that found the pool empty
   (`PacketManager::getAllocFails()`). Pool and queue both hold 32, so a full pool, not a full queue, is where
   packets are lost.
6. **`cad.ceiling`** (5-59 s, default 15): a packet whose first LBT refusal or final-gate deferral
   (`Packet::_zc_lbt_since`) is that old is sent through `startSendRawNoLbt()`. `configure()` cancels RX and loads
   a config with `LORA_CAD_MODE_NONE` (a CAD-mode change needs the chip at rest), the driver transmits without CAD,
   and the next `configureRx()` restores LBT the same way. The receive gates in steps 1-2 still apply, the
   duty-cycle budget is never bypassed, and the send does not end the LBT refusal streak. Counted as `ceil:` in
   `get lbt.stats` (LLD 02 §27, LLD 03 §29, ADR 0006 amendment).

**RX Flow**:
1. `lora_recv_async()` with callback. SX126x RX (re)starts (`rx_start` / `rx_duty_cycle_start` ops) clear `IRQ_ALL` and reset the RX-busy signals; after a packet the reception is re-armed before the callback runs.
2. ISR writes to 8-slot SPSC ring buffer (drops NEW packet on overflow).
3. Main thread drains via `recvRaw()`.

**Config Caching**: Avoids redundant `lora_config()` calls. Fast-path for TX↔RX transitions when only direction differs. `recoverRxState()` clears the cache (`_config_cached = false`) so post-recovery RX goes through the full path.

### 5.2.1 RX-Busy Gate (TX-during-RX prevention)

`LoRaRadio::isReceiving()` is the single software source of truth for "currently receiving" and is consulted at three sites: dispatcher initial gate, dispatcher final gate, and `startSendRaw`'s last-moment gate. Logic:

```
isReceiving()
  ├─ false if !_in_recv_mode || _tx_active
  ├─ true  if hwIsReceiving()         ← per-adapter; clears only on grace/deadline release
  └─ isChannelActive() RSSI fallback  ← sub-preamble-threshold energy
```

For SX126x, `hwIsReceiving()` → `sx126x_is_receiving()` reads in this order:
1. **`zc.rx_packet_active`** latch (no SPI). Set on `HEADER_VALID` when the interrupt work reads the status (`sx126x_zc_irq_note()`); cleared on every terminal event and RX (re)start. Covers the full payload phase. Bounded by a payload deadline: `header_seen_at_ms` is stamped when the latch is promoted, and once `sx126x_max_payload_ms()` (255-byte airtime at the current SF/BW, CR 4/8, LDRO on, +25% +100 ms) has elapsed the latch is released and the sticky PREAMBLE/SYNC/HEADER bits cleared. Continuous RX has no symbol timer, so without this a `HEADER_VALID` whose packet never completes would hold the TX gate closed until reboot; the DC parked-RX watchdog does not cover it (DC-only, and it treats the latch as a legitimate in-flight packet).
2. **Mutex-busy conservative** — if the radio mutex is taken and the operation is a reception, return true (the interrupt work is likely mid-`RxDone`).
3. **Duty-cycle sleep phase** — with `LORA_RADIO_OP_RX_DUTY_CYCLE` and BUSY high, return false without SPI: the chip is asleep, and a status read would wait for the next RX window. `checkSend()` then defers on `isRadioReady()` (`hold-ready`, one slot draw) instead of transmitting at the start of that window (ADR 0006 amendment 2026-11-30). After a preamble the chip stays in RX with BUSY low, so steps 4-5 still run.
4. **`HEADER_VALID` raw bit** — covers the microseconds between DIO1 firing and the work handler running.
5. **`PREAMBLE_DETECTED` raw bit with SF-aware grace** — `PREAMBLE_DETECTED` is masked off DIO1 (fires on noise), but visible in the IRQ register. On first observation, `is_receiving` records `zc.preamble_seen_at_ms`; subsequent calls return true until either `HEADER_VALID` promotes the latch (timestamp reset) or `(preamble_len + 8) × 2^SF / BW` ms elapses — at which point the bit is explicitly cleared and TX is allowed. Grace scales with SF: ~82 ms at SF8, ~786 ms at SF12.

The poll path is otherwise non-destructive — IRQ bits are cleared only by the work-handler bulk clear (on any DIO1 event), explicit `clear_irq_status(IRQ_ALL)` at every RX (re)start, the grace-expiry one-bit clear for foreign preambles, and the payload-deadline clear in step 1.

### 5.2.2 CAD-Timeout Recovery

`Dispatcher::checkSend()` tracks `cad_busy_start` while `isReceiving()` keeps the TX gate closed; every reception that ends resets it. If `getRxStuckDuration()` elapses (max(10 s, 3 x max-packet airtime); upstream uses `getCADFailMaxDuration()`, 4 s from the first hold), the dispatcher calls `_radio->recoverRxState()` and then tries the pending transmit. That attempt still passes the final `isReceiving()` gate and the driver's LBT CAD, so a fresh busy reading re-queues it; nothing is transmitted over a CAD busy, except a packet past `cad.ceiling` (§5.2). `LoRaRadio::recoverRxState()` does:

```cpp
hwCancelReceive();              // ends the reception: standby, then sleep
atomic_set(&_in_recv_mode, 0);  // resync C++ side
_config_cached = false;         // force full lora_config on the way back
startReceive();                 // fresh entry clears latch + IRQ
```

This walks the chip through rest so the next reception is a fresh entry. A bare `startReceive()` on a running reception only takes the new callback (the in-place path), which would leave the stuck IRQ bits and latch as they were.

### 5.2.3 Received Header Without Payload CRC

In explicit-header mode the chip checks the payload CRC only when the received header says one is present. ZephCore and MeshCore always transmit with CRC on, so with `packet_crc_disable` false every driver rejects a frame whose received header has the CRC flag off, as it rejects a CRC error: not delivered, counted as a receive error, RX restarted.

| Driver | Flag read at RX done |
|---|---|
| SX126x, incl. STM32WL | register `0x076B` bit 4 (DS Table 12-1), patch 0003 |
| LR11xx | `lr11xx_radio_get_lora_rx_info()` (`GetLoRaRxHeaderInfos`, UM §7.2.14) |
| LR20xx | `crc` of `lr20xx_radio_lora_get_packet_status()` |
| SX127x | `RegHopChannel` `CrcOnPayload` in loramac-node `SX1276OnDio0Irq` (module patch 0001) |

One register or command read per received LoRa frame. GFSK and a CRC-off configuration are unchanged. Evidence and limits: `devdocs/lld/03-radio-contract.md` §15.

### 5.2.4 Heltec SX126x receive workaround

With `CONFIG_ZEPHCORE_SX126X_HELTEC_REG_PATCH`, the driver sets register `0x08B5` bit 0 while awake under its
configuration lock, before configuration ends in warm sleep. The register joins RX gain and TX modulation in
the retention list and is reapplied after AGC recalibration. There is no post-RX adapter write. Configuration
and initialization propagate SPI/retention errors; the void AGC path logs them and completes its normal cleanup.

### 5.3 Noise Floor EMA

Algorithm in `triggerNoiseFloorCalibrate()`:
- 8 RSSI samples per tick, take median (insertion-sort midpoint)
- Confirmation: a seed, or a median ≥ 6 dB below the floor, is read again 10 ms later (the RSSI start-up dip after
  an RX entry the sampler cannot see); `c` in `get cad.stats`
- Below thermal noise for the bandwidth (`noise_floor_min_dbm()`, -126 dBm at 62.5 kHz): dropped, never clamped in;
  `l` in `get cad.stats`
- Warm-up (8 ticks after the seed): accepts everything, running mean (1/2 .. 1/8)
- Threshold filter: reject samples ≥ floor + 14dB (after warm-up)
- Periodic bypass: every 16th tick accepts unconditionally
- EMA: `floor += round_nearest((sample - floor) / 8)`, clamped to [thermal minimum, -50] dBm

### 5.3.1 Adaptive CAD (LBT detPeak calibration)

`cadDetPeak` is a correlation peak-to-noise threshold in the despreader (not
dBm): it gates on signal *strength* ≈ link budget, blind to distance, so
raising it means "react to strong signals only, ignore faint/echo". The right
LBT sensitivity is site-dependent and cannot be derived from the RSSI floor.
`LoRaRadio::cadMaintenance()` (housekeeping tick) runs one calibration CAD
probe per `probe.interval` (default **15 s**) at a signed **level** relative
to the family's per-SF base detPeak, restarts RX, and classifies busy verdicts
with a ground-truth filter. **Key property:** the probe is *skipped* when RSSI >
floor+7 dB, so probes only ever sample the quiet/faint regime — the whole loop
is a faint-rejection tuner and `busy%` is faint-regime, not total occupancy.
The probe runs as CAD_RX: on a busy verdict the chip goes straight into Rx on
the signal (no preamble race), and the driver reports the first terminal event
within one max-packet airtime: a packet or CRC error → `tp`; a timeout after a
preamble, header or header error was seen → `u` (real, undecoded; not an FP,
since 2026-11-09); a timeout with nothing seen → `fp`; no terminal event → the
sample is withdrawn (`*_cad_rx_outcome()`, LLD 03 §18). Counters decay 6-hourly,
reset on any RF param change.

With `cad.auto on` the staircase is **knee-seeking**: probes sample op / op−1 /
op+1 (½/¼/¼); it steps **up** when the level above is ≥`CAD_KNEE_SLOPE_PERMILLE`
(5%) cleaner (steep side, below knee), **down** only on a clean flat plateau
(`≤CAD_PLATEAU_CLEAN_PERMILLE`), else holds — slope-based so convergence is
independent of a site's FP floor. Highest-priority override: **airtime / faint
cap** — step up when the operating busy rate exceeds `cad_busycap` (percent,
`set cad.busycap`, default 15, 0=off); self-targeting since only busy nodes
reach it, and effectively a faint-tolerance dial (lower = reject faint harder).
Each step needs ≥`CAD_STEP_MIN_PROBES` (120); offset clamped to **−8…+12**
*narrowed by the driver's own detPeak clamp* (SX126x 12–48, LR11xx 40–100,
LR20xx 48–90), persisted
via `Dispatcher::onCadOffsetChanged()`. The narrowing is not cosmetic: where
`base + offset` falls outside the hardware clamp, several offsets program the
**same** peak, and the staircase then compares rungs that are physically
identical and reads sampling noise as curvature. `hwCadPeakMin/Max()` report the
driver clamp and `CadController::levelMinEff()/levelMaxEff()` derive the usable window, so every
level the controller can reach is a distinct configuration and the `pk` shown by
`get cad.stats` is what the chip was actually given. It binds on the LR2021, whose
4-symbol base is 51 at SF5–7 (effective −3…+12) and 54 at SF8 (−6…+12); the
LR11xx's lowest base of 56 already lands exactly on the 48 floor at −8, so its
full window is usable and it keeps the static range. AN1200.48 recommends 21–29
for SX126x (base from Semtech's LBM table, bandwidth-aware), tuned to catch faint — LBT may deliberately sit above
it. Probe +
offset plumbing is per-driver extension API (`*_cad_probe`,
`*_cad_set_peak_offset`, `*_cad_base_peak`); LBT CAD runs 4 symbols (set in
`buildModemConfig`; the SX126x driver encodes the count as the chip's `cadSymbolNum` code, which until build
20261110f it did not, so SX126x ran 16, LLD 03 §20), drivers scale their blocking-CAD timeout to
`nSym·Tsym + margin`. CLI: `get cad.stats` (3-rung window, `*`=operating, `bc:`=cap),
`set cad.auto/offset/probe.interval/busycap/reset`. SX127x: unsupported (no HW
CAD). Full mental model + tuning: `ADAPTIVE_CAD.md`.

### 5.4 LR1110 Driver Errata Workarounds

The custom `lr11xx_lora.c` driver handles several LR1110 firmware bugs:
- **CMD_ERROR IRQ**: Benign error flag on several write commands — cleared silently
- **RX buffer drift**: Buffer base shifts 4 bytes per packet → `clear_rxbuffer()` after every RX
- **Header error**: Can shift buffer pointer → standby before RX restart
- **DIO1 stuck HIGH**: 5-cycle detection → full hardware reset + recovery
- **BUSY-high wedge**: a command racing the autonomous `SetRxDutyCycle` sleep phase can leave the chip BUSY-high with DIO1 low. No IRQ ever fires, so the event-driven driver never re-arms and the node goes permanently deaf. A wedge-recovery watchdog on its own work queue (`lr11xx_wedge`, `K_PRIO_COOP(7)`) checks every 3 s: after 12 s of DIO1 silence it polls the BUSY GPIO continuously for 250 ms, and a dwell with no low edge means a genuine wedge → hardware reset + RX restart. False-positive free by construction — a healthy chip, continuous or duty-cycled, always drops BUSY low within one cycle. Reads the GPIO only (no SPI), so it cannot itself disturb the chip or race the autonomous DC state machine.
- **Duty-cycle ownership (BUSY is not a mode flag)**: UM §7.2.6 ends the RxDutyCycle loop on exactly three events — a packet (chip returns to the configured fallback, `STDBY_RC`), a host `SetStandby`, or **an NSS falling edge waking the chip from the sleep phase**, for which the manual adds "the user should send the `SetStandby(...)` command". Every host command is an NSS edge, so a command landing in the sleep phase silently ends the cycle: no IRQ, no flag, and every re-arm site hangs off RX_DONE or an error, which cannot fire on a receiver that is no longer listening. The node goes deaf until something independently calls `startReceive()` — which is precisely what the periodic housekeeping tick removed in `fe6e585` (2026-07-28, three days after the 1.16.7 tag) had been doing, and why the duty cycle "worked" in 1.16.7. Measured on a T1000-E 2026-08-24: **10 packets against an SX1262's 94** over 85 minutes with the cycle armed; parity with it off.

  The guard this replaces was a BUSY read before each command, and it cannot be made correct here. BUSY is high in the sleep phase (command fatal) **and** through ordinary Rx (command harmless), so the pin does not distinguish them — 406 of 407 sampler bursts refused with the cycle armed, 76 of 76 with it off — and it is check-then-act regardless, since the chip can enter sleep between the read and the NSS assert. The driver takes ownership instead: every command that must reach the chip in a duty cycle ends the cycle first with the `SetStandby` the manual asks for and re-arms it explicitly: the RSSI bracket (`lr11xx_rssi_begin()` / `_end()`), RX boost, and the claim of the radio by a transmit, CAD or recalibration (`lora_radio`, LLD 04 §21). `is_receiving()` is deliberately *not* bracketed — it runs on the TX gate, where standing the cycle down would end the reception being asked about — and answers from the DIO1-stamped latch with no bus access. Restored parity to 10/10, the sampler to zero refusals, and adaptive CAD from 2 probes in 9 h to ~20 per 5 min. Identical treatment in the LR2021 driver, whose DS §6.3.8 states the same three rules word for word (**untested on hardware** — no X1 available).

  Two consequences worth keeping straight: the per-packet re-arm skips the standby after RX_DONE (the driver's `in_standby` flag) because the chip has already performed it to spec, and the Rx-boost re-apply was dropped from the duty-cycle paths — §7.2.6 saves and restores the device configuration across each wake, so it was a redundant write inherited by analogy from the SX126x, which genuinely does need one (DS §9.6 retention list).

- **Stale SPI reply read as data**: a read is two NSS windows (command, then answer) with a BUSY wait between them. `wait_on_busy()` returns immediately on a BUSY that reads low and cannot distinguish "command finished" from "BUSY has not risen yet", so the answer window can clock out the chip's default status / IRQ stream instead of the payload — silently, since the caller parses IRQ bits as a plausible short integer. `lr11xx_hal_read()` therefore checks the stat1 command-status byte it used to discard and re-issues the command (3 attempts) unless it reports `CMD_DATA`. Same guard in the LR2021 HAL; upstream MeshCore hit this as [PR #3261](https://github.com/meshcore-dev/MeshCore/pull/3261).
- **Boot-time HF_XOSC_START_ERR**: after a POR the chip calibrates before it knows a TCXO is fitted, so a TCXO board latches the bit before the driver sends anything. `lr11xx_hw_init()` logs and clears it before SetTcxoMode, so the error read after Calibrate reports only real failures. It used to warn `System errors at init: 0x0020` on every T1000-E boot (LLD 04 §20).
- **DIOs driven in sleep**: init and the hardware-reset path send DriveDiosInSleepMode(true), so the IRQ line cannot float during the duty cycle's sleep phase and fake a DIO1 edge (whose handler would put an NSS edge into a live cycle). It needs LR1110 firmware 0x0306 or later; on older firmware the driver logs a warning and relies on the board's `GPIO_PULL_DOWN` on `irq-gpios`, which every LR1110 board has (LLD 04 §19).
- **RX duty cycle**: wired via `SetRxDutyCycle` MODE_RX, sized by the shared adapter math (same as SX126x). The earlier "broken, 23-40% loss" verdict was a window-sizing bug (over-sleep + no header budget), not a chip defect — default-off, HW-verify before production use.

### 5.5 SX127x and LR2021 Paths

- **SX127x** (`CONFIG_ZEPHCORE_RADIO_SX127X`): uses Zephyr's loramac-node LoRa backend instead of the native driver (`CONFIG_LORA_MODULE_BACKEND_LORAMAC_NODE`). Patch `0004-lora-sx127x-62k5-bandwidth` adds the 62.5 kHz bandwidth MeshCore defaults to. No RX duty cycle and no RX gain boost on this path. Reference board: TTGO LoRa32 (SX1276).
- **LR2021** (`CONFIG_ZEPHCORE_RADIO_LR2021`): custom driver in `patches/zephyr-new/drivers/lora/lr20xx/` (copied into the Zephyr tree at configure time, like LR11xx). **Validated on the SenseCAP MeshTracker X1** — RX, TX, LBT and RX duty cycle all confirmed on hardware after a full driver audit (2026-08-12). `promicro_lr2021` builds but is untested; its module was destroyed by overvoltage during bring-up. Notable properties that differ from the SX126x/LR11xx paths:
  - **Firmware Patch RAM.** DS §22.3 calls the PRAM "highly recommended"; without it the chip runs unpatched. `lr20xx_load_pram()` has the SDK (driver v2.1.0) write the 563-word image (patch version 0x16) from `0x801000` and activate it with opcode `0x012D`, then checks the magic word at `0x800FF8` and that the chip reports the image's version — so the `PRAM loaded:` log line is proof the chip took this patch, not merely that the writes were accepted. Volatile: reloaded from both reset paths, survives every sleep this driver issues (all with retention).
  - **Hardware CAD→TX (`CadExitMode = 0x10`).** The chip runs the LBT CAD and, on a clear channel, transmits itself with no host round-trip. Payload and packet params are staged *before* `SetLoraCAD` and DIO1 stays enabled across it. Bounded by `cad_timeout`, which is 24 bits of 32 MHz periods = **524 ms max Tx timeout** — transmits whose airtime exceeds that take the classic CAD→host→`SetTx` route rather than being truncated (at SF7/BW62.5 the crossover is ~96 bytes).
  - **Front-end calibration is a point calibration, not a band.** `CalibFE` takes up to three individual frequencies (4 MHz steps, bit 15 = LF/HF), unlike the SX126x/LR11xx `CalibrateImage` freq1/freq2 band with datasheet-prescribed edges. It is issued only at config, after a hardware reset, and on the temperature-drift recalibration — never on the Tx/Rx path (DS §6.4.2 keeps the values on chip across retention sleep). (It used to also ride the AGC-reset path; that path no longer exists on this family, and the caller it had explicitly skipped CalibFE anyway, so nothing was lost when it went.) Both 4 MHz neighbours of the operating frequency are calibrated, nearest first, because the SDK rounds the argument up where the chip's own default truncates down.
  - **Side detectors** (multi-SF receive) are LR2021-only; see `lr20xx_configure_side_detectors()`. Mutually exclusive with CAD, whose SF ordering constraint is the inverse.
  - **Regulator and crystal options from devicetree**, re-sent after every reset by `lr20xx_apply_supply_cfg()`. `regulator-dcdc` switches to the SIMO DC-DC (SetRegMode 0x02), only when the PRAM loaded, since the patch carries the DC-DC workarounds; it is set on the two Seeed EVK boards, whose Wio-LR2021 module fits the LXA/LXB inductor. Every other board stays on the LDO. `xtal-temp-comp` (default `"relative"`) has the chip correct crystal self-heating drift during Tx, and is skipped whenever a TCXO is in use (the chip refuses it). That covers the W12 and both EVKs; the NTC input is never enabled (LLD 05 §20).
  - **Per-packet frequency error** is decoded and accumulated (`get freqerr`) — diagnostic only, nothing acts on it.
  - **Reads are status-checked.** The two-window read (command, BUSY wait, answer) can clock its second window before BUSY rises, in which case the chip streams status / IRQ instead of the payload — `GetRxPacketLength` then returns `irq[31:16]`, exactly 4 with `RX_DONE` set, and a real frame is read out of the FIFO at the wrong length. `lr20xx_spi_read_frame()` accepts an answer only when the stat1 header reports `CMD_DATA`, re-issuing the command otherwise (3 attempts). Safe to retry because the Rx FIFO pop is not on this path (`lr20xx_hal_direct_read_fifo()`, single window, structurally immune).

#### 5.5.1 LR2021 driver design notes

Why the driver is shaped the way it is. Kept here rather than in comments; the
code carries only units, datasheet references, and the constraints that would
break something if violated.

**PA power.** `pa_lf_table[]` is Semtech's `smtc_shield_lr2021_common_pa_lf_pwr_cfg`
(usp v1.3.0 `examples/radio_hal/pa_tables_lr20xx_common.c`, Clear BSD), its whole-dBm
entries from −10 to +22 dBm, and `lr20xx_get_pa_cfg_for_power()` mirrors
`lr20xx_get_tx_cfg()` from `ral_lr20xx_bsp.c`. The table it replaced (the older
`LR20XX_PA_LF_CFG_TABLE`) was not monotonic between 12 and 16 dBm on the bench.
`pa_hf_table[]` is the HF table from the same file (−17…+12 dBm), untested on
hardware (LLD 05 §21). `half_power`, `pa_duty_cycle` and `pa_lf_slices` are a
**matched triple per target power** — not independent knobs, which is why the
board-level `pa-hp-sel`/`pa-duty-cycle` devicetree properties were removed. The
register is half-dBm (DS Table 7-20, the SDK's `power_half_dbm` parameter name,
DS Table 7-16, and the BSP field name all agree); an earlier table modelled it as
an opaque calibration value and transmitted +22 dBm requests at 17.5 dBm. Values
are chip-level for Semtech's reference design: Semtech applies a per-board
matching-network correction separately via
`radio_utilities_get_tx_power_offset()`, which ZephCore does not yet have, so
absolute radiated power is uncalibrated. RadioLib's "optimised" LR2021 table
(#1768) is deliberately not used. It was measured at 434 MHz, and against its own
sweep data it delivers about 16.4 dBm for a +22 dBm request (LLD 05 §20).

**Front-end calibration.** DS §6.4.2 stores calibration on chip, and it survives
every sleep this driver issues (all with retention), so it does **not** belong on
the Tx/Rx path — Semtech's `ral_lr20xx_init()` calibrates once at init and never
during operation. It runs only at `lora_config()`, after `lr20xx_hardware_reset()`
(a chip reset discards it) and in `lr20xx_recalibrate()`. `CalibFE` takes up to three
**point** frequencies in 4 MHz steps, unlike the SX126x/LR11xx `CalibrateImage`
band pair with datasheet-prescribed edges, so the operating frequency can be used
directly. The argument is quantised and the SDK rounds **up** where the chip's
own no-argument default truncates **down**, so both 4 MHz neighbours are
calibrated, nearest first — sidestepping an undocumented reuse rule. (The
"±20 MHz" tolerance comes from a BSP comment, not the datasheet.)

**LBT and CAD_LBT.** `lr20xx_cad_arm()` uses **LoRa CAD** (`SetLoraCadParams` /
`SetLoraCAD`) with the per-SF `det_peak` of DS Table 6-19 — not the generic
RSSI-threshold CAD, which cannot see a LoRa signal below the noise floor. The two
commands have **different exit-mode encodings**; always use
`lr20xx_radio_lora_cad_exit_mode_t`. With `CadExitMode = 0x10` the chip performs
CAD→Tx itself, removing ~3.9 ms of host round-trip (measured). Its `cad_timeout`
doubles as the Tx timeout and is 24 bits of 32 MHz periods = **524 ms maximum**,
so transmits whose airtime exceeds that take the classic host path instead — at
SF7/BW62.5 the crossover is roughly a 96-byte payload. Without that guard the
timeout wraps and truncates the packet on air. The driver offers it to the shared
layer as `cad_tx_start` (`lr20xx_cad_tx_start()` answers `-ENOTSUP` above the
ceiling); a clear verdict makes the operation the transmit in the interrupt work.
The packet is written to the TX FIFO *before* the CAD, so a busy verdict leaves it
there; both send paths therefore clear the FIFO before every write. Without that,
each busy verdict added one packet of lag to every later transmit until a reset
(fixed 2026-11-17, LLD 05 §19).

**RX duty cycle.** An NSS falling edge terminates the cycle (DS §6.3.8), so
incidental pollers must not issue SPI into a sleep window, and every claim of
the radio (transmit, CAD, RSSI, RX boost) stands the cycle down with `SetStandby`
first. `lr20xx_rx_duty_cycle_start()` issues `SetStandby` before re-arming, because a header or CRC error does **not**
terminate the loop (§6.3.8 ends it on packet *reception*) and re-arming a live
cycle is refused — a refusal that latches CMD_ERROR, holds DIO1 high and used to
drive the safety path into a five-strike hardware reset.

**Wake budget.** `hwWakeupTimeUs()` is per-device because the TCXO dominates:
DS Table 3-23 gives 1 ms warm start plus 115 µs STDBY_RC→Rx, and duty-cycle sleep
powers the VTCXO regulator down so the oscillator restarts on every wake. A board
declaring `tcxo-startup-delay-ms` that inherits the base class's flat 1500 µs
oversizes its sleep window and drops window-edge preambles regardless of signal
strength.

**Firmware Patch RAM.** Loaded from both reset paths and verified by the magic
word at `0x800FF8` and the patch version, so the `PRAM loaded:` line is proof the chip took the patch
rather than that the writes were accepted. Lost on reset, preserved by retention
sleep.

### 5.6 Default Radio Parameters

| Parameter | Default | Notes |
|-----------|---------|-------|
| Frequency | 867.935 MHz | ShadoW 868 profile; 434.030 MHz with `CONFIG_ZEPHCORE_DEFAULT_LORA_433` |
| Bandwidth | 62.5 kHz | |
| Spreading Factor | 8 | |
| Coding Rate | 4/8 | |
| Preamble | 16 symbols | |
| TX Power | 22 dBm | Clamped by `CONFIG_ZEPHCORE_MAX_TX_POWER_DBM` |

---

## 6. Application Layer

### 6.1 Class Hierarchy

```
mesh::Mesh
├── BaseChatMesh (contacts, channels, messages, connections)
│   └── CompanionMesh (BLE protocol, phone sync, offline queue, ACK tracking)
├── RepeaterMesh (ClientACL, RegionMap, CLI, rate limiting, neighbor tracking)
├── RoomServerMesh (store-and-forward BBS; reuses repeater ACL/region/CLI)
└── ObserverMesh (listen-only; publishes packets to MQTT over WiFi — ESP32)
```

### 6.2 CompanionMesh

Handles the binary BLE protocol with ~50 command opcodes. Key features:
- **Offline queue**: circular buffer with peek/confirm pattern (survives BLE drops); `CONFIG_ZEPHCORE_OFFLINE_QUEUE_SIZE`, default 128 frames (173 B each; MeshCore's 256 kept on boards that ask for it)
- **ACK tracking**: 8-slot table, computes expected ACK = SHA256(secret + hash)[0:4]
- **Contact iteration**: Streaming protocol with `lastmod` filtering for incremental sync. The dump advances only
  while a client is connected and every connected transport has room; it is cancelled when the last client leaves
- **Lazy write batching**: dirty contacts and channels are written 5 s after the last change, so a burst (a contacts import) is written once; a contact change that only refreshes liveness waits up to an hour (`LAZY_WRITE_LIVENESS_MS`)
- **Protocol versioning**: V2/V3 frame format negotiation with phone app
- **Ed25519 signing**: 3-phase flow (start→data→finish) for signing up to 8KB
- **Flood scope**: Transport key filtering for region-scoped sends
- **Off-grid mode** (upstream "client repeat", user view in `OFFGRID.md`): the companion forwards, unfiltered, only
  while `client_repeat` is set **and** `prefs.freq` is one of upstream's off-grid frequencies (433.000 / 869.495 /
  918.000 MHz). `helpers/OffgridPolicy.h` holds that rule and the prefs transitions; `allowPacketForward()`, the
  boot-time load, `CMD_DEVICE_QUERY` byte 80 and both device UIs go through it. The app's `CMD_SET_RADIO_PARAMS`
  sets frequency and flag together, as upstream. The device toggle and the companion's `set repeat` call
  `CompanionMesh::setOffgridMode()`: on = nearest off-grid frequency, the one left kept in `zc.og_home`; off = back
  to it. BW, SF, CR and TX power are never touched

### 6.2.1 V-Contact (Loopback Admin Contact)

ZephCore-only feature (no Arduino equivalent). The companion synthesizes a CHAT
contact named `v<node_name>` that exists only toward the connected app.
Incoming messages receive a redirect to the app's Command Line; commands do
not run in this chat. The firmware uses it to emit unsolicited notices:
CLI and button state changes (GPS, buzzer mode, LEDs), button-initiated
power-off, a one-shot low-battery alert, `Прошлое выключение: низкий заряд` at the boot after a low-battery
shutdown, on a companion with the step counter the day's steps, and sunrise and sunset (`sunset [on|off]`, prefs
`sun_notice`, on by default). The sun notices need the clock set (not before `FIRMWARE_BUILD_EPOCH`) and a
position (`node_lat`/`node_lon` not both 0); the main thread's 5 s housekeeping tick runs `sun_notice_tick()`
(`helpers/sun_notice.h`, host-tested) over `sun_times()`, which reports an event only when one tick to the next
(at most 10 min apart, forward) crosses it, so a boot, a clock sync or a jump never reports one already past.
Polar day and night report nothing. A reboot announces nothing: its hardware cause is in the boot log and in
`get pwrmgt.bootreason`.
With an app connected, button-initiated power-off queues `Powering off: button`
on the mesh thread and leaves eight seconds for the app to fetch it before
System OFF. The RP2040 has no System OFF in Zephyr: `adapters/board/rp2040_poweroff.c` implements
`z_sys_poweroff()` (Kconfig `ZEPHCORE_RP2040_POWEROFF` selects `HAS_POWEROFF`) by moving clk_ref/clk_sys to
the crystal, stopping the other clocks, both PLLs and the ROSC, and putting the crystal DORMANT with no GPIO
wake armed: power-on is RUN or a supply cycle, at hundreds of µA rather than System OFF's ~1 µA. Without a
connected app, shutdown proceeds immediately; the
offline queue does not survive System OFF. Power-on after System OFF is the
`sw0` button by default — the T1000-E lives by its single button. A board
whose RESET button alone should power it on opts out with
`zephcore,no-wake-after-poweroff` on its `sw0` node (the T-Echo and the ThinkNode M1 do). Any key with that
property also has its GPIO SENSE and latched detect cleared before System OFF, so a SENSE armed by its driver
(`sense-edge-mask`, the T-Echo touch pad) cannot wake the board either.

**Identity**: seed = `SHA256("zc-vcontact" || self_prv_key || counter)`,
pubkey = that seed's Ed25519 public point — stable per node, unique per device.
It is a **real curve point**, which the bare hash it replaced was not: a random
32-byte string decompresses to a valid Ed25519 point only ~50% of the time, so
half of all nodes advertised a v-contact that strict clients reject on contact
upsert and DM build ("peer pub_key is not a valid Ed25519 point"). ZephCore
never noticed because it only `memcmp`s this key. The `counter` byte re-rolls
the key on the protocol-reserved `0x00`/`0xFF` prefix (P = 2/256 per try).

Seeding from the *private* key keeps the v-contact unlinkable to its node by
outsiders, and its private half is **derived and dropped** — never stored,
never signs, never does ECDH. Only this node can recompute it.

**No-RF invariants** (all enforced in `CompanionMesh`):
1. `vcontactHandleFrame()` intercepts `CMD_SEND_TXT_MSG` (and the handful of
   other opcodes that must succeed) *before* any contact lookup — the CLI runs
   and the reply is written straight into the offline queue. **No packet
   object is ever created**, so nothing can reach the dispatcher or radio.
2. The v-contact never enters the real contacts table (`CMD_ADD_UPDATE_CONTACT`
   for its key is intercepted — it keeps only the app-owned `flags` byte, in
   `prefs.v_contact_flags`, and replies OK), so it is never in the RF RX
   matching path. Every other pubkey-addressed opcode (login, telemetry,
   binary req, path discovery…) misses `lookupContactByPubKey()` and fails
   `ERR_NOT_FOUND` before a packet exists.
3. Even a hand-crafted over-the-air packet addressed to the derived pubkey is
   inert: unknown dest, undecryptable by everyone including this node.

**App plumbing**: appears as a virtual tail entry in the `CMD_GET_CONTACTS`
iteration (and `+1` in the CONTACT_START total); pushed as `NEW_ADVERT` on
runtime enable and rename, `CONTACT_DELETED` on disable. Send/ack choreography
is synthesized (SENT + immediate SEND_CONFIRMED, trip time 0). CLI replies are
chunked at ≤150 chars on line breaks (offline-queue frames cap at 172 bytes).

`_vcontact_lastmod` is re-stamped once per app session at `CMD_APP_START`,
before the `CMD_GET_CONTACTS` that follows it. Without that the timestamp only
moved on boot/rename/identity-import, so the app showed an ever-growing "last
seen" age *and* — because the sync gate is `_vcontact_lastmod >
_contact_iter_since` — the v-contact was streamed exactly once ever, leaving
the app holding a contact the node no longer mentioned.

**App-side delete is session-scoped** (`_vcontact_app_hidden`): the v-contact is
withheld from sync and adverts for the rest of that session, and returns at the
next `CMD_APP_START`. It deliberately does **not** touch
`prefs.v_contact_enabled` — the v-contact is an ordinary entry in the app's
contact list, so a "purge all contacts" walks it like any other, and the old
behaviour (delete ⇒ pref off) let a routine purge silently disable a firmware
feature with no way back except the USB CLI. Durable disable is node-side only:
`set v.contact off`. Notices queued while hidden stay in the offline queue and
drain on the next connect; only their `MSG_WAITING` prompt is suppressed.

**Clock gating (no 1970 timestamps)**: while the RTC has never been synced
(time < firmware build epoch) the v-contact is *deferred* — withheld from
contact sync and adverts, and notices are buffered in a small RAM slot
(`_vcontact_pending`) instead of queued with an epoch-0 timestamp.
`vcontactClockSynced()` activates it and flushes the buffer; hooked at
`CMD_APP_START` (covers hardware-RTC boards, already valid), successful
`CMD_SET_DEVICE_TIME` (typical app connect flow), and GPS time sync.

**Resend dedupe**: app retry attempts reuse the message timestamp (only the
attempt byte changes); `_vcontact_last_ts` suppresses re-execution — a dupe
gets the full ack choreography but the CLI does not run twice. Side effect:
sending the identical command twice within the same wall-clock second only
executes once (same app-side timestamp). Synthesized `est_timeout` is 3 s so
the app's retry timer doesn't race the loopback confirmation.

**Stats**: `CompanionCLICallbacks` overrides
`formatStatsReply`/`formatRadioStatsReply`/`formatPacketStatsReply` with the
repeater's `StatsFormatHelper` JSON, so `stats-core`/`stats-radio`/
`stats-packets` return real data over USB and the v-contact.

**Notices ride the offline queue** — emitted while nothing is connected, they
are delivered on the first app connect/sync. RAM-backed: lost on reboot and bounded by
`CONFIG_ZEPHCORE_OFFLINE_QUEUE_SIZE`.

**Settings** (companion `v.*` CLI namespace, prefs offsets 152–154 plus
`v_contact_flags` at 166):
- `set/get v.contact on|off` — default on. The only durable disable; turning it
  off also clears `v_contact_flags`, since the app drops the contact.
- `set/get v.batteryalert <mV>|0|default` — default = board auto-shutdown
  threshold + 200 mV (so the alert wins the race against the 90 s shutdown
  confirm window), 3500 mV on boards without auto-shutdown. Alert latches
  once per discharge cycle; re-arms on external power, recovery above
  threshold + 150 mV, or threshold change.

**Alerts group** (server roles, `app/BatteryAlert.cpp`): the low-battery alert, the
daily `bat.stats` report and the power notices go to `alerts.group`, public
(`#name`, key = SHA-256 of the name) or private (bare name and a 16-byte key,
`battery_prefs` record v5). `alerts join` takes a ZJ1 slip (`helpers/JoinToken.h`,
the format of `tracking join`; `helpers/AlertGroup.h` turns it into the stored
form) and switches the group at once; after any change the node posts
`alerts join <slip>` to the new group. Every group command runs remotely too.

**Wait for charge** (`chargewait [on|off]`, `get|set chargewait.threshold`; repeater and
repeater bridge where auto-shutdown is built): `PowerPolicy` reuses the
auto-shutdown sampling (30 s, three readings in a row, no start on external
power) and calls the server loop's hook; `helpers/ChargeWaitPolicy.h` holds the
prefs transition. Start: forwarding off, GPS off, LEDs off, buzzer off,
`meshtimesync` on; the previous values go to `prefs.json` (`zc.cw_saved`,
`zc.cw_buzz`; the buzzer mode is not otherwise a server pref), so a reboot
mid-wait keeps waiting and re-mutes the buzzer at boot. End: the threshold's
battery-curve charge + 5 points, then the stored values come back. Entry and
exit each post a notice to `alerts.group` (`BatteryAlert::noticeMessage()`,
the auto-shutdown text with another headline); the exit one adds the wait's
length from `chargewait_since` (RTC seconds at entry). A notice that would
exceed one 160-byte message shortens the node name, at a UTF-8 boundary. Mid-wait
the CLI refuses the commands that change the five settings
(`chargeWaitParksCommand()`, ahead of the role on USB and remote), and the
server loop drops the GPS button/switch actions; the button UI asks
`mesh_charge_wait_active()` before an LED or GPS toggle.

**Low-battery policy** (`app/PowerPolicy.cpp`, companion and the server roles,
UI or headless): the v-contact alert above (companion only) and auto-shutdown
(`autoshutdown [on|off]` at `autoshutdown.threshold`, kept in
`auto_shutdown_threshold_mv`; `auto_shutdown_mv` is the live cutoff, 0 = off; companion default
`CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS`, **3200 mV on nRF52** (3300 with the LiPo profile), 0 elsewhere
because ESP32 cannot tell USB power from battery; the server roles start with 0
and, when it fires, post a notice in `alerts.group` and power off once it is
on the air). Both sample every 30 s on the
housekeeping tick, act on the third low reading in a row, skip on external power,
and treat anything under 2000 mV as "no battery" (a board without a cell reads
0). A shutdown with an app connected sends a v-contact notice and waits a short
grace (8 s) for it to be fetched; a server has nobody to tell and stores the
reason (`Low Voltage`) for the next boot instead. The UI only draws the warning
(`ui_show_low_battery()`). A stored 3300 mV (the old default) is migrated to
3200 once (`zc.aoff_set`). The lowest cutoff and wait-for-charge threshold is the board's
`CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MIN_MILLIVOLTS` (2800; 3000 on the MeshTracker X1; 3200 with the LiPo profile, which is also the
server-role default there); the prefs sanitizer raises a cutoff saved below it to it and leaves auto-shutdown on.
The LiPo profile, `CONFIG_ZEPHCORE_BATTERY_LIPO` in a board.conf (ThinkNode M1, M3, M8, T1000-E, LilyGo T-Echo), sets the cutoff to
3300 on nRF52 and the floor to 3200. The policy is wired into the shared server loop
(`server_main_common.cpp`), so the threshold is a server CLI command too, and
`zc.auto_off_mv` / `zc.aoff_set` are common prefs keys rather than
companion-only ones.

### 6.3 RepeaterMesh

Autonomous operation features:
- **Authentication**: Password-based login; replay protection by each client's newest accepted timestamp (`ClientInfo::last_timestamp`, RAM only: logins and CLI must be newer; requests have their own mark, `last_req_timestamp`, which every login resets to its timestamp; a blank-password re-login of a known client moves only that one). At boot every client starts at the node's clock less 10 s (`REPLAY_BOOT_SLACK`), so frames recorded before a reboot do not run again, as long as the clock survives the reboot (RTC chip, or a warm reboot). A CLI text or room post is taken only if it is printable text (UTF-8, tab, LF, CR) followed by nothing but zero padding, or, for a plain text, by its attempt number and the `0x5A` padding hint of zcpfs builds (`StrHelper::isTextThenPadding`); anything else is dropped before the timestamp check. A text that is one of the node's own last 16 CLI replies is dropped too (`ReplyEchoGuard`). A login's password follows the same rule, a blank-password login at or below the client's mark gets no reply, and a login only ever raises a client's role (repeater and room server). A room keep-alive is 9 bytes then zero padding. A path return is taken only with extra type RESPONSE, ACK or the 0xFF filler (`Mesh::onRecvPacket`, every role). Chat nodes apply the same rule to every received text (`BaseChatMesh::onPeerDataRecv`)
- **Permission levels**: GUEST(0), READ_ONLY(1), READ_WRITE(2), ADMIN(3)
- **Region filtering**: `RegionMap` with transport key matching per flood packet. Un-scoped floods (`mesh::isUnscopedFlood()`: plain floods, and transport floods with code 0 as upstream 1.18.0) go to the wildcard `*`, whose deny-flood flag and `flood.max.unscoped` apply to both, as upstream since `bd882a2a` (LLD 02 sections 16-17)
- **Rate limiting**: 4 requests per 120s (discovery), 4 per 180s (anonymous), 4 failed logins per 180s: after the fourth no password is checked, the right one included, until the window ends (`RateLimiter::blocked()`). An empty stored admin password matches no login
- **Node discovery**: answers discovery requests only while forwarding is on. With `advert.interval` and `flood.advert.interval` both `0` the node is hidden and does not answer, as upstream (`isHiddenNode()`); the request still counts against the discovery rate limit
- **Neighbor tracking**: RSSI/SNR/name/timestamp table (`CONFIG_ZEPHCORE_MAX_NEIGHBOURS`, default 50 slots), with the radio each entry was heard on (always side a outside the forwarder)
- **Node state**: ACL, regions, transport keys, `FwdFilter`, time sync and neighbours live in a `RepeaterShared` that the role passes in, with the packet manager; the forwarder's two sides share one
- **Temporary radio params**: `tempradio` command applies freq/bw/sf/cr via `LoRaRadio::setRadioOverride()` (does not mutate `_prefs`); auto-revert timer calls `clearRadioOverride()` to fall back to saved prefs
- **WiFi+MQTT uplink** (ESP32, `CONFIG_ZEPHCORE_REPEATER_UPLINK`): `RepeaterUplink.cpp` reports packets observer-style while still repeating; configured via `set uplink.*` CLI
- **No Bluetooth; BLE update by the bootloader**: `boards/common/repeater.conf` sets `CONFIG_BT=n`, so the image carries no BLE host, controller or DFU service, and nothing in it drives the nRF52 RADIO (it stays in its reset state, off). `start ota` on nRF52 writes GPREGRET 0xA8 and resets; the Adafruit bootloader runs BLE DFU with its own stack and takes `<board>-<role>-OTA-<commit>.zip`. The radio is on only while the bootloader is.

### 6.3.1 ForwarderMesh

Two radios, one node (ADR 0015). `app/ForwarderMesh.cpp` builds two `ForwarderSide`s, each a `RepeaterMesh` on its
own `LoRaRadio` (`lora0` = side a, `lora1` = side b) with its own `StaticPoolPacketManager` send queue, sharing one
`RepeaterShared` (ACL, regions, transport keys, `FwdFilter`, twin guard, failed-login limiter, time sync, neighbours) and side a's failed-datagram budget and one `SimpleMeshTables`.
`main_forwarder.cpp` hands `server_main_common.cpp` a `ServerRole` with `mesh_b`/`prefs_b` set, so the server loop
runs both sides' `loop()` and maintenance, with one TX-drain wake per side.

- **Forward only**: `queueRetransmit()` and `routeDirectRecvAcks()` hand the packet to the other side, which draws
  the delay from its own LBT window and tracks the retransmit in its own `ContentionTracker`. Nothing is
  retransmitted on the arrival radio.
- **Crossing check**: `RepeaterMesh::allowPacketForward()`, which asks the role's `roleAllowsForward()` after its
  checks and before it records anything (request limit, twin guard), so a packet the forwarder refuses leaves no
  trace. The forwarder's answer is the direct-next-hop neighbour check (`forwarder::isDirectCollision()`), then
  `ForwarderRules` (`helpers/ForwarderRules.cpp`). Both decisions and the hold bound are host tested.
- **Cross-radio hold**: `holdTxForOtherRadio()` defers a side's TX while the other radio reports a packet in
  progress (`LoRaRadio::isReceivingPacket()`), for at most one maximum-length packet's airtime (`forwarder::holdForOtherRadio()`).
- **Prefs**: side b in `prefs_b.json`; `forwarder::copySharedPrefs()` keeps the shared fields equal on every save, and again at boot from side a, whose file is written first.
- **CLI**: `forwarder::routeCliLine()` sends a line to a side by its `.a`/`.b`/`.peer` suffix before
  `RepeaterMesh::handleCommand()` runs it; `fwd ...` is handled by the node.

Build with `boards/common/forwarder.conf` plus a conf that adds `lora1` (rak4631: `rak13300.conf`). User view:
`docs/FORWARDER.md`.

### 6.4 RoomServerMesh

Headless store-and-forward shared message room (BBS). Clients log in with the admin or guest password and post messages; the server pushes each new post to every other logged-in client (per-client sync cursor + ACK). Reuses the repeater's ACL, region filtering, and USB CLI, and its composition root: `main_room_server.cpp` hands `server_main_common.cpp` a `ServerRole`, so the room runs the repeater's deadline-driven loop, where the post push engine is one more deadline (`RoomServerMesh::msUntilNextPush()`). The post ring is `CONFIG_ZEPHCORE_MAX_UNSYNCED_POSTS` slots (128, RAM only); `room.posts` keeps the newest 1..that many (32 until set) (`helpers/RoomPosts.h` compacts the ring when it shrinks). Build with `boards/common/room_server.conf`.

### 6.5 ObserverMesh

Listen-only node (ESP32 only): receives LoRa packets and publishes them to an MQTT broker over WiFi STA (`adapters/mqtt/`, `adapters/wifi/`). Never transmits. Configured at runtime via serial CLI (credentials in `observer_creds.cpp`); build with `boards/common/observer.conf`. Its event loop runs the Dispatcher's deadline-driven radio maintenance (noise floor, AGC watchdog, image recalibration; no CAD probing) on a one-shot timer, as the servers do.

The observer and the repeater uplink publish the same status JSON (`helpers/MeshcoreJson.h`): `stats` carries `battery_mv`, `uptime_secs`, `debug_flags`, `queue_len`, `noise_floor`, `tx_air_secs`, `rx_air_secs`, `recv_errors`, `packets_recv` and `packets_sent`; `repeat` is top-level. CoreScope derives airtime percentages and the receive-error rate from the deltas of these counters.

### 6.5.1 KISS modem

Upstream's `examples/kiss_modem` (protocol: [kiss_modem_protocol.md](kiss_modem_protocol.md)). `app/KissModem.cpp/h`
keep upstream's text, with ZephCore changes fenced; `src/main_kiss_modem.cpp` is the composition root. No `Mesh`
or `Dispatcher`: the modem drives `LoRaRadio` directly, and the main loop runs the radio's maintenance (noise floor,
CAD, AGC/drift) as the Dispatcher would. The host serial is the chosen `zephcore,kiss-uart` node (upstream's
`KISS_UART_RX/TX`: header pins to an SBC, baud rate from its `current-speed`), else the CDC-ACM port, else the
console UART, through `adapters/transport/ZephyrUartStream` (an Arduino `Stream` over interrupt-driven RX/TX rings).
USB is brought up in every case, so the CDC port keeps the 1200-baud DFU touch. The console driver is off in this
role so nothing else writes to the port; with a `zephcore,kiss-uart` other than the console it may be turned back
on, and a build assert rejects a console on the KISS port. Event-driven: serial input, LoRa RX and TX-done, host
output drained, and a one-shot for the sooner of `KissModem::msUntilNextTx()` and the radio's maintenance
deadline. Differences from upstream:
- An LBT refusal from `startSendRaw()` returns to the CSMA slot wait until the wait-clear bound (1.5 × the
  airtime of a 255-byte packet from the start of CSMA), then reports TX failed; upstream reports it at once.
- A transmit times out only once the radio has concluded it, as in `Dispatcher::loop()`.
- `SetRadio` outside the `ZC_RADIO_*` ranges (NodePrefs.h) is refused with `HW_ERR_INVALID_PARAM`.
- No periodic AGC reset: the radio's own deaf-aware maintenance replaces it, as in every role. Protocol v2's AGC
  interval commands answer `Unsupported` and GetCapabilities leaves bit 0 clear.
- Protocol v2 FEM control is RX gain only, where the board wires `lna-bypass-gpios` (answered by `KissBoard` in
  `main_kiss_modem.cpp`, as upstream's board CLI would); boosted RX gain on SX126x, LR11xx and LR2021, not SX127x.
Radio settings live in RAM only (upstream: the same); the identity is `/lfs/repeater/_main.id`, shared with the
server roles. No UI: at boot the LEDs are driven off and a display is blanked (`mc_display_off()`, or
`oled_sleep()` without the display UI), as a server leaves them after its auto-off. Host tests: `UNIT-KISS-*`
(`tests/unit/kiss_modem_tests.cpp`). Not released from `zephcore.yml`; the release workflow compiles it for rak4631
and xiao_esp32c3. Build with `boards/common/kiss_modem.conf`.

### 6.6 CommonCLI Commands

System: `ver`, `board`, `reboot`, `start dfu`, `start ota`, `erase`
Config: `set name/freq/radio/tx/flood.max/password/...`, corresponding getters
System (power): `poweroff`/`shutdown`, `get pwrmgt.support/source/bootreason/bootmv`
GPS: `gps`, `gps on/off/sync/setloc/advert`, `gps fix/once/period/fix_stats/diag` (upstream's 1.18 GPS CLI, helpers/gps_cli_text.cpp), `gps guard [on|off|accept]`, `gps fence`, `gps ref` (`CONFIG_ZEPHCORE_GPS_GUARD` builds), `get gps`, `set gps duty <sec>`, `get|set advert.loc`
Sensors: `sensor get/set/list` (upstream's `SensorManager` settings: `gps`)
Companion extras: `autoshutdown [on|off]`, `get|set autoshutdown.threshold`, `get|set v.contact`, `get|set v.batteryalert`, `help`
Stats: `stats-core/stats-radio/stats-packets`, `clear stats`
Time: `clock`, `clock sync`, `time <epoch>`, `meshtimesync [on|off]`

Repeater USB `help`/`?` bypasses the bounded command reply buffer and prints the
complete role catalogue. Remote mesh admin uses categorical help: `help` lists
groups and `help <group>` returns one group. A tagged remote reply has 158 bytes
including its terminator; local-only secrets and destructive commands are not
advertised remotely. Repeater power and battery commands have separate `power`
and `bat` groups, and the `flood.*` settings have their own `flood` group; bridge controls and configuration share `bridge`.
The `access` group follows `id` and contains both password settings and `setperm`.
Repeaters reject `start ota` and `stop ota` on USB and remote CLI.
The shared `clkreboot` command is removed ([ADR 0010](adr/0010-remove-clkreboot.md)).
The `stat`, `log` and `sys` groups follow all optional groups.
The `log` group is present only with Zephyr logging; bridge help follows the
selected BLE or ESP-NOW transport. RF help uses a shared `get/set:` heading with individual setting names. The `mesh`, `flood`, `ui` and `bridge.cfg` groups list one `get/set` line per setting. Remote help omits commands whose hardware
support is absent or whose repeater callback has no implementation.
Companion remote mesh CLI has the same packet-sized
categorical `help` model and exposes operational ZephCore settings to contacts
with remote CLI permission, one command per line (groups `rf`, `rf.adv`, `advert`, `flood`). Identity and WiFi secrets, BLE PIN, RF changes,
battery calibration, automatic-shutdown changes, the battery alert threshold, `v.contact`, display and input rotation, the time commands (`clock sync`, `time`, `tz.offset`), `set tracking.interval`, `set wifi.enabled`, power-off, firmware update and
erase remain local; `bat` and `geo save` run remotely. Command handlers render into the full local scratch buffer before
the reply is bounded to the remote packet, so local handlers cannot overflow a
remote reply. A remote `sos` or `tracking on|off` command carries a silent-operation
flag into the asynchronous state machine: command acknowledgement, repeated waiting
messages, tracking reports and the final SOS transmission do not play a notification.
Local USB/app/UI actions retain their normal sound policy.

Full command reference with constraints and remote-admin restrictions: `CLI_commands.md`.

---

## 7. Hardware Adapters

### 7.1 BLE (`adapters/ble/`)

- Nordic UART Service (NUS) with AUTHEN permissions on CCC + RX (forces pairing)
- Passkey-based MITM pairing (SC + MITM + Bonding), runtime configurable PIN via `app_passkey` callback
- DisplayOnly IO capability — phone enters passkey displayed on device / known to user
- Advertising always uses `BT_LE_ADV_OPT_USE_IDENTITY` — exposes the stable identity address even when privacy is enabled, preserving Android connect-from-app
- `CONFIG_BT_PRIVACY` **disabled** on nRF52840 / MG24: identity address is advertised directly; both iOS and Android work without RPA. Android's Flutter BLE plugin fails `connectGatt()` to RPA-advertised devices from app context.
- `CONFIG_BT_PRIVACY` **enabled** on ESP32-S3 (`boards/common/esp32_common.conf`): the Espressif controller's privacy-OFF Secure-Connections path produces a MIC failure against iOS (HCI disconnect `0x3d` at encryption start). Privacy ON keeps the controller on its working SC path. `USE_IDENTITY` advertising preserves Android compatibility. Do **not** remove `USE_IDENTITY` while ESP32 privacy is on.
- Pairing triggered reactively: phone hits ATT error 0x05 on secured attribute → initiates SMP pairing (Apple Accessory Design Guidelines §55 compliant — no proactive Security Request)
- **Unpaired-connection timeout (15 s)**: a connection that never reaches security L2 is disconnected. With `CONFIG_BT_MAX_CONN=1` the stack stops advertising while the slot is held, and the companion advertising watchdog skips any state where a connection exists — so a client that connects and never pairs (a scanner app left open, iOS routinely) otherwise makes the node invisible until it is power cycled. Every characteristic on both services is `*_AUTHEN`, so an unsecured connection can do nothing and the drop costs a legitimate client nothing. Armed in `connected()`, cancelled by `security_changed()` at L2+ and by `disconnected()`; the expiry handler reaches the connection via `bt_conn_foreach()` rather than `current_conn`, which belongs to the Bluetooth callback thread.
- TX congestion control: queue (12 frames) + overflow buffer + retry + timeout watchdog
- Fast/slow advertising switching with post-disconnect flap prevention
- DLE (Data Length Extension) to 251 bytes
- One of the companion transports served at the same time (BLE, USB/UART, TCP; [7.6](#76-wifi--mqtt--tcp-transports))
- Debug: build with `debug.conf` plus `-DCONFIG_ZEPHCORE_BLE_LOG_LEVEL_DBG=y` for adapter-level DBG logging

### 7.2 DataStore (`adapters/datastore/`)

- **Internal**: LittleFS on flash (`/lfs`), 256-byte cache for reduced flash I/O
- **External**: Optional LittleFS on QSPI (`/ext`) with auto-migration. The flash is `zephyr,deferred-init` and `/ext` is
  not automounted (`boards/common/qspi-ext.dtsi`): `zephcore_fs_mount_ext()` brings it up on first use, because a
  boot-time probe could beat a cold power rail (first boot after a UF2 update) and silently drop to internal flash.
  Roles that keep nothing on `/ext` (repeater, room server, observer) put the flash into deep power-down at start-up
  (`zephcore_fs_ext_power_down()`), with chip-select held high; a factory `erase` resumes it and puts it back
- **BLE bonds**: NVS (`storage_partition`, 0xD0000 on nRF52) via Zephyr settings backend (≥1.16.2)
- **Prefs**: `prefs.json` through upstream's `ConfigSerializer`, with upstream's key names for shared fields and ZephCore's own under `zc` (see §13); the older binary file is read once to migrate and kept
- **Contacts**: 152-byte records, stored on external flash if available
- **Channels**: 68-byte records (4 pad + 32 name + 32 secret)
- **Blobs**: Fixed-size records with LRU eviction by timestamp

**First-boot migration (3-way FS self-heal)**

A marker file `/lfs/_zc_init` is written after the first clean ZephCore boot. On every subsequent boot it is present and the logic below is skipped. On first boot (marker absent), `ZephyrDataStore::adoptVolume()` (called from `main_companion.cpp` before `bt_enable()`) picks one of three paths:

1. **No prefs, or a legacy prefs file whose radio preset is implausible** → full LFS + NVS format. `prefsRadioImplausible()` range-checks `freq`/`sf`/`bw` at our offsets (a `prefs.json` is always ours). Covers fresh installs and foreign volumes.
2. **Valid ZephCore prefs + `/lfs/settings` present** → NVS-only erase (`formatNVSOnly()`). ZephCore ≤1.16.1 stored BLE bonds in `/lfs/settings` (file backend); ≤1.16.1 used 0xD0000 as app code, so bytes there may pass NVS sector validation and hang `settings_load()`. Identity/prefs/contacts are preserved; re-pairing is required.
3. **Valid ZephCore prefs + no `/lfs/settings`** → skip format entirely. NVS was already initialised by ZephCore ≥1.16.2; bonds survive the upgrade.

Loading also range-checks `freq`/`sf`/`bw` and falls back to the compile-time defaults on out-of-range values, so a misread file never corrupts the radio config.

### 7.3 GPS (`adapters/gps/`)

- State machine: OFF → ACQUIRING → STANDBY (with warm standby on supported hardware)
- 5 consecutive good fixes required before reporting. A good fix is a satellite solution (GGA quality
  GNSS or DGNSS) with ≥4 satellites; an estimated fix (quality 6, dead reckoning) counts as no fix,
  because its time is the module's own clock and its position the last one
- Multi-constellation: GPS+GLONASS+Galileo+BeiDou with fallback
- Airoha receivers (`HAS_GPS_AIROHA`: `airoha,ag3335` or `airoha,ag3352q` before `gnss-nmea-generic` in the `gnss`
  node's compatible; T1000-E, MeshTracker X1, ThinkNode M8): on the first boot, when
  the device holds no settings (`gps_set_first_boot()`), `$PAIR066` (GPS+GLONASS+Galileo+BeiDou) and `$PAIR513` (save in
  the module's flash) are sent; the first fix after them can take long. Nothing is sent on any later boot or power-on,
  an upgrade included, and never the PMTK/PCAS/UBX set: it stops the X1's NMEA output after one fix cycle
- T1000-E / MeshTracker X1 (AG3335): multi-GPIO power sequencing; standby is the module's RTC backup sleep
  (`$PAIR650,0` before `GPS_EN` is cut, VRTC kept, a `GPS_RTC_INT` pulse wakes it). ThinkNode M8 (AG3352Q): the same
  command, sent with `idle_int` (alias `gps-idle-int`) pulled low, `GPS_EN` cut only once
  the NMEA has stopped (up to two attempts of 1.2 s on the main thread), and a reset pulse wakes it; before a full off
  (`gps off`, not a duty-cycle sleep) `$PAIR511` first writes the ephemeris to the module's flash (1 s);
  its backup supply is not switched, so this sleep is its only off state, `gps off` included; the X1 does the same by
  `CONFIG_ZEPHCORE_GPS_OFF_KEEPS_STATE`, at the cost of the backup current while the GPS is off
- Standby depth is decided from the duty interval alone, on every board: up to `prefs.gps_standby_max`
  (`set gps standby`, default 3600 s) the module keeps its state (backup sleep, standby pin, VRTC), beyond it the
  board's full power-off is used, as it is for `gps off`. `gps_power.cpp` maps the two onto the pins a board
  declares; a board with one off state uses it for both
- GPS time blocks phone time sync for 2 hours after last fix
- Three files: `ZephyrGPSManager.cpp` (states, fix validation, public API), `gps_power.cpp` (power line / PMU rail / UART sleep commands, UARTE PM), `gps_module_cfg.cpp` (GNSS-API or PMTK/PCAS/UBX configuration, `get gps diag`); `gps_internal.h` carries the feature detection
- **Main thread only.** The GNSS callbacks (system work queue) only validate and post: a validated fix is snapshotted and handed to the fix callback by `gps_process_event()` on the main thread, so the callback sets the clock and the node position directly. The UI's GPS toggles post an action too; the GPS page redraw is requested only after the main thread applies the state and invokes the enable callback.
- The SoC light-sleep lock is held only while ACQUIRING (`gps_hold_sleep_lock()`, tracked 1:1), never through standby
- Boot probe (upstream's GPS detection): the first acquire window since boot must parse a GGA or RMC sentence
  (`zephcore_gnss_rx_count()`) within 10 s, or the module is powered off and `gps_is_available()` is false until the
  next boot (`gps`: `Error, gps provider not found`); `prefs.gps_enabled` is kept. For boards whose optional GPS header is empty
  (LLD 10 §21)
- Boot: servers apply `prefs.gps_enabled` like upstream's `applyGpsPrefs()` (`zc.gps_set` in prefs.json marks it a real choice; older files are upgraded to on once, because older firmware ran the GPS regardless). The observer parks its GPS (`gps_park()`)

**Duty cycle vs always-on**

`gps_wake_interval_ms` (initialised from `prefs.gps_interval`) controls the mode:

- **Duty cycling** (`gps_wake_interval_ms > 0`): after acquiring 5 good fixes the GPS powers down; the state machine wakes it again after the configured standby interval. The fix callback fires and then the GPS sleeps.
- **Always-on** (`gps_wake_interval_ms == 0`): the GPS never powers down. `consecutive_good_fixes` is reset after each promotion so the 5-fix gate cycles continuously, streaming fresh positions. Flash writes and fix callbacks are rate-limited to once per `gps_acquire_timeout_ms` to avoid hammering storage.

`gps_set_poll_interval_sec(0)` switches to always-on live; persisted via `prefs.gps_interval` (set by `set gps duty 0` or `gps period 0`; prefs.json key `gps.int`).

**One-shot (`gps once`, `gps_start_once()`)**

From off, the GPS is powered on for one bounded acquire window (the cold-start one) and powered off again after a validated fix or the timeout, in either mode; `gps_enabled` is true meanwhile, prefs are not written. `gps on` during the window keeps it on (and drops the timeout when always-on); `gps off` ends it. In standby it wakes the GPS, while acquiring it extends the window, both as `gps_request_fresh_fix()`.

**Fix statistics (`gps fix_stats`, `gps_get_fix_stats()`)**

Per acquire window: the time from its start to its first good fix (4+ satellites), last and longest, and the run of windows with a good fix or ending without one. A window cut short by `gps off` counts as neither. RAM only.

**GPS guard (`CONFIG_ZEPHCORE_GPS_GUARD`, off by default, upstream's `GPS_GUARD`)**

`helpers/gps_guard.{h,cpp}` (`GpsGuard`, host-tested) checks every real fix in `gnss_data_cb` under `gps_mutex`: fewer than 4 satellites, HDOP above 4.0, outside the Kconfig region box, outside `gps fence` metres of the reference position (servers: the configured `lat`/`lon`; companions: none) or a jump faster than 250 km/h from the last trusted fix rejects it and restarts the five-fix count; five consecutive fixes within 100 m make it trusted. Only a trusted fix becomes `current_pos` and completes validation, so an untrusted one sets neither the position nor the clock. In `gps_process_event()` the GPS time is checked against the RTC (`gps_set_clock_source()`) before `gps_fix_cb` gets it: a current trusted fix, not before the build day minus one, at most 10 min from a plausible clock, after the first accepted sync only 5 s + 100 ppm of the time since. A rejected time is passed as 0 (position only) and clears `gps_has_time_sync()`, so the app or the mesh may set the clock. The same offset for an hour raises an alert (`gps guard`, a log warning); `gps guard accept` takes the GPS time. Any non-GPS clock set (`time_sync_report()`) drops the drift anchor. prefs.json `gps.guard` / `gps.fence`, upstream's keys, written only by guard builds.

**Timeout split**

Two separate timeouts apply to acquisition:

- `CONFIG_ZEPHCORE_GPS_FIRST_FIX_TIMEOUT_SEC` (default 300s): the cold-start window, used for every acquisition that follows a full power-off: the first one after `gps_enable()` (boot, `gps on`; `gps off` is a full power-off on every board but the ThinkNode M8 and the MeshTracker X1) and every wake from a standby longer than `prefs.gps_standby_max`. Longer to allow almanac download and poor reception. `gps firstfix` (`prefs.gps_first_fix`, prefs.json `gps.ffix`) overrides it at runtime, `gps_set_first_fix_timeout_sec()`: 0 = no limit (the window ends at a fix; a `gps once` window keeps the Kconfig bound), at most 86400 s. Repeaters take it for the first window after enable only.
- `CONFIG_ZEPHCORE_GPS_FIX_TIMEOUT_SEC` (default 120s): the normal per-wake timeout for all other acquisitions (warm start).

Like the standby depth, the choice follows from the duty interval alone, never from the board.

**Repeater mode**

Repeaters and room servers default to `CONFIG_ZEPHCORE_REPEATER_GPS_INTERVAL_SEC` (48 h) for GPS duty — GPS wakes only for a periodic time-sync fix (5-minute acquire window). The interval is now unified with companion via `prefs.gps_interval` and is configurable at runtime via `set gps duty <sec>`; persists across reboots.

**GPS duty users: tracking, nav, geo, sos**

The four features share one GPS. Each on ensures the GPS is powered and sets its own duty (tracking and
nav 0, geo 120 s); the configured duty lives in `prefs.gps_interval` and no feature writes it, so it
survives reboots and nested on/off orders. When a user leaves and one of the higher-rank three is still
active, nothing is touched; when only geo remains, its 120 s pin is re-asserted; with nobody left the
GPS returns to the user's setting (the slide switch, else `prefs.gps_enabled`: `gps on` keeps it running,
`gps off` powers it down) and the live duty to `prefs.gps_interval` (`companion_gps_user_left` in
main_companion.cpp). Tracking, nav and sos outrank geo. After a reboot
tracking and nav are gone (runtime state) and the configured duty returns; geo persists (`prefs.geo_on`).
The `wp save`/`geo save` pipeline is not a user: it force-leases the GPS for one fix and hands the
receiver back to whoever holds the lease now (`helpers/GpsLease.h` — tracking, nav, sos, save, geo;
UNIT-GPSLEASE-001). A feature that started while the save waited owns the GPS and configures it
itself; with nobody left the GPS returns to the user's setting, as above. `gps off`/`set gps duty`/`gps period <value>` and the UI GPS toggle are legal only while the lease is free, and
nav and the save pipeline are mutually exclusive (each refuses the other). The target slot is pinned
when the save is requested — re-selecting points while the fix is pending (`wp <n>`, double-tap
cycle) does not redirect the save, and a set name is never overwritten (only an unnamed `FREE` slot
becomes `SAVED`). Navigation pins its target the same way (`nav_slot` at `nav start`): a re-selection
does not redirect a running route.

**Tracking reports (companion)**

Every report interval measures displacement measurement to measurement: 25 m or more is a walk and
reports at once (`helpers/TrackingMessage.h`, host-tested), anything within it is GPS drift and
stands still — GNSS speed takes no part in the decision. A standstill is not silent: a `🅿️ <dur>`
heartbeat — how long the node has not been moving — goes out every third interval after the last
movement, and the walk that resumes one opens with the same number (`🅿️ <dur>`) only when no
heartbeat went out; a heartbeated stand already told the story. A heartbeat is a link-alive beacon,
not a track point: it never waits in the deferred backlog and is dropped when it cannot go out. A
lost fix keeps the pre-gap state — standing through it stays a standstill, moving through it stays a
walk — and sends one `🛰️` notice per outage. A report no neighbour repeated
is deferred (below).

**Tracking group (companion)**

Reports go to one group channel (`prefs.tracking_group_name` + `tracking_private`). A `#name`
group derives its key from the name — public by construction; a bare name carries a custom 16-byte
key (created by the app, or minted by `set tracking.private 1`) and is a private group. The lookup
(`companion_get_tracking_channel`) fails closed for a private group with no channel: a report is
dropped rather than sent under a derived key. Key material never leaves local CLI or vContact, and
re-pointing at a group never rotates a key it already carries. A `ZJ1` join
token (`helpers/JoinToken.h`, host-tested) packs name+key into one pasteable
slip for `tracking join`: scrambled with a fixed mask, CRC-16 guarded, base32
packed — obscured and typo-proof, not encrypted.

**Tracking deferred backlog (companion)**

A tracking report that no neighbour repeated reached nobody. Its point (fix time + coords) waits in a
24-slot ring (`helpers/TrackingBacklog.h`, host-tested) and is re-sent as `🕓 HH:MM 📍 <link>` lines —
two points per message, the one place where the fix's wall-clock time is shown (`tz.offset` local).
Live reports keep their format while the ring is empty. The head is probed 2.5 min before each
report — the whole ring drains before the report is due, so the scheduled point goes out live as
always. A fresh point joins the tail only while older points wait, so a later report never overtakes
an earlier one. A send's verdict is the ContentionTracker dupe
count asked after the whole 10 s dupe window (`extractDupeCount > 0` = heard, the joystick's criterion): heard drops
the points the message carried and the ring then flushes one message per 10 s; not heard keeps them
and the head is probed again in the next report window (every 60 s while `tracking off`, so an ended
session still flushes). The ring evicts the oldest of its 24 points (~2 h at the 5-minute minimum
interval) — the newest positions are the ones a searcher needs.

**Boot advert (all roles)**

Every companion announces itself with a flood advert right after the startup chime
(`sendSelfAdvert(true)` in main_companion.cpp); the server roles send the same wide hello from their
deferred initial advert (server_main_common.cpp, flood instead of the old zero-hop). The advert is
the node's introduction at power-on, before any notice a profile may add after it.

**Power on/off notices (`CONFIG_ZEPHCORE_POWER_ANNOUNCE`)**

A personal-profile flag (default n — `mama.conf` opts in): a short notice to the tracking group at
power-on (`🚀 Устройство включилось!`) and before a manual power-off (`📴 Устройство выключается!`).
A low-battery power-off sends the same family channel the statistics notice (`Отключение!` with
charge, temperature, uptime and the GPS line) instead — a bare "выключается" would leave the family
guessing why. The boot
one is sent on a 5 s deadline after the boot advert rather than queued with it — `Mesh::sendFlood`
de-prioritizes adverts (pri 3 vs text pri 1), so a text queued alongside would jump the advert in the
TX queue. The power-off one rides the manual-shutdown handler (right after the shutdown melody) and
the low-battery policy, both keeping their 8 s grace so the notice reaches the air before System OFF.

**Geofence (`geo`, companion)**

One saved point (`prefs.geo_lat_e7/geo_lon_e7`, via `geo save`, a bare `set geo.center` or `set geo.center <lat>,<lon>`) and one radius in meters
(`prefs.geo_radius_m`, default 200, range 50..50000) guard the node itself (ADR 0017). `geo on` pins
the GPS at 120 s when it is the only user (see the ownership rules above) and is refused only while a
point save is running. The toggle persists (`prefs.geo_on`): a stored `on` re-pins the duty at boot and
the first fix reports the zone state once (`geofence_boot_arm`). `geo save` (also a bare `set geo.center`) is the `wp save` pipeline
with a geo target; it and a coordinate `set geo.center` play the save melody. Evaluation is per fresh fix (age ≤ 30 s)
on the main-thread fix event (`helpers/GeoFence.h`, host-tested): exit fires on the first fix
beyond the radius, return on dropping below radius − 50 m (hysteresis clamped to radius/2 under
100 m, so a minimum-radius zone keeps a return band), and each event fires once per state change.
Both alerts go to the tracking group as hidden LoRa messages (`sendGroupMessage` without the local
queue — never in the sender's own group feed, no vContact path), formatted by `geofence_format_msg`.
The geo prefs sit in NodePrefs padding holes on purpose — companion DRAM is full and the struct must
not grow.

### 7.4 USB (`adapters/usb/`)

- **`ZephyrUSBCDC`** (every role): the USB device and its CDC ACM class, the 1200-baud touch into the bootloader, DTR
  tracking, and `zephcore_usbd_detach()` before a reset (a soft reset leaves the ESP32-S3's PHY attached). A host that
  went away is reported as a DTR drop in three cases: DTR low, VBUS removed, and a bus reset. The reset case exists
  because the CDC class keeps the old line state across a reset, so nothing else says that the port the host had open
  is gone (a hub resetting upstream leaves VBUS up). Bus suspend, resume and reset also reach a second callback.
  While a host is on the bus (from reset, configuration or resume until suspend or VBUS loss) the module blocks
  ESP32 light sleep: sleep stops the USB clock and the host loses the device without being told.
- **`ZephyrCompanionUSB`** (companion): the wired companion transport, over the CDC port or a plain UART
  (`zephcore,companion-uart`). Framing: `<` (to the node) or `>` (from it), a little-endian 16-bit length, the payload;
  a first byte that is printable and not `<` starts the text CLI instead. It has its own receive queue and an
  interrupt-driven 2 KB TX ring whose "drained" callback paces the contact dump and the text CLI's `help`, which is
  longer than the ring; CLI lines received meanwhile wait until it is sent.
- **Session rule**: a session starts on the first inbound frame or CLI line and ends on a DTR drop as defined above.
  While the bus is suspended (the computer asleep with the port open) the session is kept but is not a connected
  client: nothing is queued for it, and it does not hold up the clean-up that runs when the last client leaves. Each
  change reaches the main loop as a connect or a disconnect.
- Servers (repeater, room server, observer) use the CDC port as their serial console; the KISS modem uses it for
  its binary stream.

### 7.5 Board (`adapters/board/`)

- Battery ADC with optional regulator-gated voltage divider, 8-sample average (boards with `zephyr,user` ADC node; MG24 has no battery divider, ADC disabled). A board with a fuel gauge (AXP2101) reads voltage and charge from it instead; one with an nPM1300 charger (XIAO nRF54LM20A) reads the voltage from the PMIC's own ADC through the sensor API and takes the percentage from the discharge curve
- Board hardware with no Zephyr driver is set up by an optional `boards/<platform>/<board>/board_init.c` (compiled in when present, registers itself with `SYS_INIT`). The T-Impulse Plus uses it for its SGM41562 charger on I2C1: charging on, watchdog off at boot, re-asserted every 20 s and reapplied if the chip reset (LLD 10 §22)
- UF2 bootloader entry via GPREGRET magic (0x57 = UF2, 0xA8 = BLE DFU)
- TX LED bracketing for LoRa transmissions (gated by the LED master switch below)
- Bootloader version detection via flash memory scan
- Battery reading cached 10 s for every caller (UI, telemetry, stats, alerts), under a mutex
- `powerOff()` (CLI `poweroff`/`shutdown`, UI power-off, low-battery shutdown all end in `zephcore_power_off()`, `board/zephyr_poweroff.c`): UI hook (heartbeat, display), GPS/sensor/buzzer rails off, LoRa held in reset, sw0 SENSE armed (nRF) and SENSE cleared on no-wake keys, then the board's `zephcore,poweroff-gpios` driven inactive (a soft-power latch, or a GPIO-enabled rail the latch would keep on: RAK4631 P1.05 + WB_IO2, RAK3401 1W FEM enable + WB_IO2), System OFF. With `CONFIG_ZEPHCORE_POWER_ON_HOLD_MS` (ThinkNode M8: 1000, its sw0 is button E and its `wake-key2` the encoder push) a wake by sw0 (`RESET_LOW_POWER_WAKE`) boots only if sw0 and `wake-key2` (where the board has it) are held together that long, with 0.5 s to bring both down; otherwise (three 10 ms samples apart in a row), `power_on_hold_check()` (POST_KERNEL 41, before the display, radio and sensor drivers) runs the hardware half of the power-off again (`power_off_hw()`: LoRa reset, wake key armed, power latch, System OFF). A USB plug-in is `RESET_POR` and boots as before
- Upstream's pwrmgt getters: reset cause from `boot_info`, the last fatal error from `fatal_reboot.c`'s `__noinit` record (reason, pc, lr, thread; resolve pc with `addr2line` on the same build), shutdown reason from the `/lfs/shutdn` marker, battery voltage at boot

**Telemetry** (`REQ_TYPE_GET_TELEMETRY_DATA`, every role, upstream's shape): battery on channel 1, then `sensors.querySensors()` (`adapters/sensors/ZephyrSensorManager.cpp`): GPS position on channel 1 while the GPS is on and has a fix, each environment sensor and power-monitor channel found at boot on its own channel from 2 up (probe order), board-local analog sensors (T1000-E) on channel 1; then the MCU temperature on channel 1 (the SoC's die sensor: the `die-temp0` alias, which is `coretemp` on ESP32-S3/C3/C6, else the Nordic nodelabel `temp`; omitted where there is none: classic ESP32, STM32WL, MG24). Power monitors are suspended after probe and resumed only around each read. Of the INA drivers only the INA219 has PM, and its suspend is power-down (`patches/zephyr/0020`); a monitor that fails to wake is left out of that reply. Servers give guests battery + MCU temperature only and honour the requester's inverse permission mask, as upstream. Encoded by `helpers/compat/CayenneLPP.h`: upstream's library API and wire format, but values round to the nearest step where the library truncates.

**Clock** (`adapters/clock/ZephyrRTCClock`): `setCurrentTime()` also writes the hardware RTC when the board has one (coalesced on the system work queue; a time outside 2000-2099 is not written), as upstream's `AutoDiscoverRTCClock` writes its chip; `seedCurrentTime()` is the boot restore, not written back. A chip is adopted at boot only once it is identified (`adapters/clock/ZephyrRTCDiscover.c`), because other parts can answer at the same address: a device is passed over when two reads each show a bit set that the chip's data sheet fixes at zero, or a time field out of range, and a time is restored only from a read in which every field is valid. An RV-3028 cleanly identified in 12-hour mode has its `twelve-hour-bit` cleared first, so the chip converts its own hours. No time is taken from a cleanly identified RV-3028 whose `twelve-hour-bit` register cannot be read or reads FFh, or whose clear or re-read fails. The time is written in each chip's own encoding (the RX8130CE takes a one-hot weekday, `weekday-one-hot` in its descriptor), and an RV-3028 whose descriptor carries `rv3028-eeprom-config` (the RAK12002 on a RAK4631) has that configuration, its backup switchover, stored in the chip's EEPROM. Without a hardware RTC, the last time read is kept in no-init memory (RTC slow memory on ESP32) and restored after a reset that keeps RAM (reboot, crash, watchdog), as upstream's `ESP32RTCClock`; a power cycle starts from 1970 again. `setCurrentTime()` steps to a time at or after the current second and slews to an earlier one (`helpers/ClockSlew.h`, ADR 0013): the clock runs at 11/12 until the lead is gone, never back; a new set during a slew starts from the time shown. The chip is written on a step and once a slew has finished; the no-init backup holds the time shown. `resetCurrentTime()` steps back (`clkreboot` only). The wall clock is the epoch offset plus kernel uptime, so it is as accurate as the system clock: the 32 kHz crystal on nRF52 (+15 to +19 ppm measured on a Wio Tracker L1) and the 40 MHz crystal on ESP32 awake (+24 ppm on a XIAO ESP32-S3), but in ESP32 light sleep the internal RC slow clock, which ran +170 to +490 ppm fast (LLD 13 §17).

**LED master switch** (`helpers/led_gate.{c,h}`, `leds [on|off]`, all roles): one process-wide
flag every LED driver consults — heartbeat and unread-message LEDs in `helpers/ui/ui_common.c`, the
`lora-tx-led` in `ZephyrBoard::onBeforeTransmit()`, and the message/shutdown flashes. It lives
outside the UI layer because `ui_common.c` is only compiled when a UI is enabled, while a headless
repeater still blinks on every transmit. `ui_common.c` overrides the weak `zephcore_leds_ui_sync()`
hook so a CLI change also stops a lit heartbeat and refreshes the UI's LEDs page. Persisted in
`NodePrefs.leds_disabled` (companion offset 93; repeater offset 120, magic-encoded — see §13).
Does not cover the display backlight, which has its own UI brightness setting (`display_brightness`).
A board with none of the LED aliases the drivers read (`ZEPHCORE_HAS_LEDS` in `helpers/led_gate.h`: `led0`,
`led1`, `lora-tx-led`, `lora-tx-pwm-led`, `heartbeat-pwm-led`, `low-battery-led`, `ble-status-led`) has no
LEDs page and no `leds` commands; they are not in its USB, app or remote help either.

**Frontlight as the activity light**: a board with no LED can alias `lora-tx-pwm-led` to its
`disp_backlight_pwm` (ThinkNode M8). `ZephyrBoard` then hands the TX/RX activity to `ui_radio_flash()` in
`display.c`, which owns that PWM: the frontlight lights for each transmit (per `leds` and `leds.radio`, at
the backlight brightness) even with the backlight switched off (`bl off`), never at night (`nightmode`,
`zephcore_night_active()`); it only yields while the backlight or a lit charge light holds the PWM. The board then has the `leds` commands, and the LEDs switch (on a
watch, `UI_WATCH`, it is CLOCK → Оповещения → Вспышка instead of the LEDS page; the row cycles
`leds.radio` off → tx → rx → all). The row is there only where `lora-tx-pwm-led` is `disp_backlight_pwm`
(`UI_CLK_HAS_FLASH`); a watch with an LED of its own (M1, M5) shows the activity there. The watch's settings rows that have a CLI command post
`mesh_setting_step()` (a bit in `pending_settings`, since `pending_ui_actions` is full), and the mesh thread runs
that command through `CompanionMesh::handleCommand`, so the menu and the CLI share one validation and save path.

**LED brightness** (`set leds.brightness 0-100`): a board that aliases `heartbeat-pwm-led` /
`lora-tx-pwm-led` drives that LED through PWM (`zephcore_led_pwm_write()`), and the PWM alias wins over
`led0` / `lora-tx-led`. `CONFIG_ZEPHCORE_LED_PWM` follows the aliases: it selects `CONFIG_PWM` and stops
the server and observer mains from configuring `led0` as a GPIO, because that pin belongs to the PWM
driver. Persisted in `prefs.json` as `zc.leds_brightness`; it is not part of the legacy binary files. A new node
starts at `CONFIG_ZEPHCORE_LED_DEFAULT_BRIGHTNESS` (100; `sensecap_solar` 10).

### 7.5a Accelerometer (`adapters/sensors/AccelStream`, `FallDetector`)

`AccelStream` owns the accelerometer (SC7A20 or the T1000-E's QMA6100P): its power rail, initialisation and
read-error recovery. Users (`ACCEL_USER_FALL`, `_WRIST`, `_STEPS`) call `accel_stream_start(user, fn)`; the first
one powers the chip, the last `accel_stream_stop()` powers it down. Samples, in mg and stamped with the uptime they
were taken at, reach every user in order on the stream's own workqueue (`accel_wq`: an e-paper refresh holds the system
workqueue longer than the FIFO lasts); a `NULL` sample means the chip was re-initialised
after five failed reads. The SC7A20 runs at 50 Hz into its 32-deep FIFO in stream mode, emptied every 240 ms (the
board's INT lines are not wired: the M8 probe found neither on a free nRF pin); the QMA6100P is read one sample per
20 ms. `FallDetector` is one such user and keeps only its state machine. The SC7A20 has no power switch of its
own on the M8 (it shares the I2C_EN rail with the RTC), so stopping powers it down by `CTRL_REG1 = 0`; at boot,
after the users have started, `accel_stream_park()` does the same for a chip no user started that answers its
ID, since a warm reboot can leave the rail up and the chip sampling.

On a watch (`UI_WRIST_WAKE`, `UI_TAP_WAKE` in `ui_task.h`) `ui_set_motion_wake()` adds two more, started only
while the clock face is up (`motion_wake_apply()` on the face's show and leave):

- **Wrist raise** (`helpers/wrist_raise.h`): the face (-Z) turns from vertical to within 45 degrees of
  horizontal inside 0.8 s and holds 0.2 s; once per raise.
- **Double tap** (`helpers/tap_detect.h`): `accel_stream_tap_start()` switches the SC7A20 to 400 Hz, empties
  the FIFO every 60 ms, feeds every sample to the detector and hands every 8th to the users, so they still see
  50 Hz. A knock is a jump of 1.5 g between two samples, the second of a pair needs 0.75 g 80..450 ms later;
  the pair needs 0.4 s without a jump of 0.75 g before it, 0.35 s without a knock after it and the face up at
  its first knock. The chip's own click detector is not used: on the M8 it never reported a tap.

Both detectors are pure and pinned by host tests. Either one submits a work item on the system workqueue that
lights the display as a key press does, only while the clock face is up and the display is off.

A companion with an accelerometer counts steps (`UI_STEP_COUNTER` in `ui_task.h`: ThinkNode M8, M3, T1000-E;
`helpers/ui/steps.c`, prefs `steps`, off by default; a watch also shows them, `UI_STEPS`): the third user, started
by `steps_enable()` on the main thread and running whether the face is up or not, so the chip stays on at 50 Hz
while it is enabled (on the T1000-E, without a FIFO, a read every 20 ms). The detector (`helpers/step_counter.h`, host-tested) takes the magnitude
through two one-pole low-passes (about 2.5 Hz together) and follows its envelope, highs and lows each drawn back
to the signal over about 1.3 s. The threshold floats in the envelope's middle, as in Analog Devices' pedometer
((max + min) / 2): a step is a rise of an eighth of the envelope above the middle and a fall as far below it,
while the envelope spans at least 100 mg (a walk from about 90 mg either way; noise and 5-10 Hz shaking up to 1 g
count nothing). Unlike a fixed threshold it follows a weak walk and a pocket, where a step has a second, smaller
peak. Steps
0.25 s or less apart are one step, a gap over 2 s ends a walk; a walk counts once 8 steps came in a row, each
interval within a third of the one before, then every step. The count is an atomic in RAM, lost on a reboot;
`steps_tick()` on the main thread's housekeeping tick (5 s) zeroes it when the local day (`tz.offset`) changes and
hands back the day that ended, if the counter was on and the clock moved one day on.
`companion_steps_process()` then sends `👣 Шаги за DD.MM.YYYY: N` (the date in `date.format`) to the v-contact at
once and to the tracking group, whether tracking runs or not, at a random point up to 5 min after midnight (as a
repeater's `bat.stats`), retrying every 10 s while the queue refuses it; a report not yet sent gives way to the
next day's.
The face draws it at the left of the AM/PM row; the STEPS page (`UI_PAGE_STEPS`, before STOPWATCH) shows it large, `99 000` with the
noun under it (`helpers/steps_text.h`, host-tested), and
toggles the counter, redrawn every second while counting.

### 7.5b Alarm clocks (`helpers/ui/alarm.c`, `helpers/alarm_rules.h`)

`UI_ALARM_CLOCK` (`ui_task.h`: a companion with `CONFIG_ZEPHCORE_UI_BUZZER` that is a watch, `UI_ALARMS`, or has no
display and a `zephcore,rtc-i2c` chip — ThinkNode M3, Muzi Works R1 Neo, MeshTracker X1; the screens below are
the watch's only): five alarms in `NodePrefs` (`alarm_on`
bit mask, `alarm_min`, `alarm_days` with a bit per weekday, Monday first, 0 = once, `alarm_tune`, `alarm_name`
of up to `ALARM_NAME_SIZE` - 1 UTF-8 bytes, "" for "Будильник N"), set by the `alarm` CLI and the CLOCK page's Будильники
section, a level per alarm whose first row is the name (`mesh_alarm_step()` → the CLI on the mesh thread), handed to
`alarm.c` with `alarm_set()` and `alarm_set_name()`. The UI cuts a name to the panel's width. The mesh thread's clock push calls `alarm_tick()`: an alarm rings when its minute
on one of its days falls between the previous local time and this one (`alarm_due()`, host-tested; a gap over
`ALARM_CATCH_UP_S` is a clock jump and rings nothing); the caller switches a once alarm off and saves. Ringing
runs on the system workqueue: `buzzer_play_tune()` (past the mute and night mode) again whenever the tune ends,
on a watch the display kept on, the LEDs and the backlight on the tune's beat (`ui_led_beat()`, section 8.4; at night too,
the backlight at the night brightness), a vibration motor on it too, past the notification mode (section 8.4), and `render_alarm()` owning the panel, for `ALARM_RING_S`. While it rings the UI takes
the user's keys (`alarm_input()`; the GPS switch and charger inputs pass): a press snoozes it
`clock.snooze` minutes (5..60, `alarm_set_snooze()`; the CLOCK page steps it by 5, `alarm_snooze_next()`), one held `ALARM_HOLD_MS` stops it; the light key (`INPUT_KEY_L`) only snoozes. On a two-key watch (ThinkNode M1, M5) only ENTER does this and the page key does nothing; no key hold
enters DFU while an alarm rings, on any board. The action code the longpress / multi-tap filters later make of a raw key press taken for the alarm is
swallowed (`alarm_action_pending`), so a tap does not also arm an SOS or send an advert. `render_alarm()` draws the time and the date where the clock face has them (`face_rows()`, `face_draw_time()`),
the bell in the messages' row and the name in the uptime's, at twice the font where it fits.
The same tick sounds the hourly chime (`hourbeep` in the CLI, `chime` in prefs.json, `alarm_set_chime()`): when no alarm fired and none rings and the
tick passes the top of a local hour (`chime_due()`, host-tested, the same `ALARM_CATCH_UP_S` bound),
`buzzer_play_chime()`: `MELODY_CHIME`, or the hour in words with the voice on, which keeps the mute and night mode.
`UI_HOUR_CHIME` builds the chime alone, without the alarms, where `CONFIG_ZEPHCORE_UI_HOUR_CHIME` is set (T1000-E, no RTC
chip: after a reboot it is silent until the clock is set). The **STOPWATCH** and **TIMER** pages
(`UI_PAGE_STOPWATCH`, `UI_PAGE_TIMER`, after GPS) drive a stopwatch (`stopwatch.c`, every watch, `UI_WATCH`) and a
countdown timer (`alarm.c`, `UI_ALARMS`), both in RAM (uptime-based under a spinlock, not saved), on the UI thread.
STOPWATCH: ENTER starts or pauses it, the light key resets it; one action button enters the page first (`sw_focus`,
"Держи - открыть"), then a tap starts or pauses, the hold resets and a double tap leaves; each full minute
it runs, `sw_minute_work` flashes the backlight (`mc_display_backlight_blink(1)`) and, with a buzzer, beeps
once (`buzzer_play(MELODY_PIK)`), both keeping the mute and night mode. TIMER: `tmr_level` 0 the page, 1 its rows (`enum ui_tmr_item`), ENTER runs the highlighted one, the
encoder walks them, the light key goes back. Lengths step through `TIMER_MINUTES` (`timer_minutes_next()`); readings
are `timer_format()` (both host-tested). A timer that runs out (`timer_work` on the system workqueue) rings as
`ALARM_TIMER` (index `ALARM_COUNT`, three short beeps and a pause, `TIMER_TUNE`, named «Таймер»), and a snooze stops it. While one runs and the
page is up, `ui_pages_refresh_ms()` has the render work draw it again at the next second.

### 7.6 WiFi / MQTT / TCP Transports

- **`adapters/wifi/ZephyrWiFiStation.c`**: WiFi STA client (ESP32) used by the observer, the repeater uplink and the WiFi companion.
  The observer and the uplink run with the driver's WiFi power save (minimum modem sleep: the WiFi radio is off
  between the access point's DTIM beacons); the WiFi companion requests power save off, as before. On ESP32
  light-sleep builds the station blocks SoC light sleep until the link is ready (DHCP, SNTP) and its client has
  reported a session with `zc_wifi_station_session_up()`, and again whenever either is lost. With no such client
  (the WiFi companion) the block stays for the life of the boot. While the SoC sleeps the WiFi MAC wakes it for
  each beacon it listens to, and `helpers/pm_esp32_wake.c` refuses a sleep while the MAC's beacon timer is active.
  On light-sleep companion builds the WiFi companion runs with power save too and reports a session at once, so
  the station blocks sleep only while the link is not ready.
  The station issues the first connect request and retries a failed attempt every 10 s; a link lost after that is
  reconnected by the ESP32 driver (`CONFIG_ESP32_WIFI_STA_RECONNECT`, on by default since the 2026-11-23 Zephyr pin),
  which reports the loss as `NET_EVENT_WIFI_DISCONNECT_RESULT` and the recovery as a new connect result.
- **`adapters/mqtt/ZephyrMQTTPublisher.c`**: MQTT publisher for observed/uplinked packets. It reports its session to
  the station: up at CONNACK, down when the session ends for any reason. Keepalive: PINGREQ once a quarter of
  the 60 s keepalive is left, so a broker that enforces the keepalive without grace does not close an idle
  session.
  TLS is used without certificate verification, but the chain still has to be parsed: the uplink and observer
  builds carry P-256 and P-384 with SHA-256 and SHA-384 for that.
- **`adapters/ota/wifi_ota.c`**: WiFi SoftAP + HTTP firmware upload to MCUboot slot1 (ESP32 repeaters, requires `--sysbuild`)
- **`adapters/ota/ble_ota.c`**: MCUmgr SMP over BLE into MCUboot slot1 (ESP32 companions built with `--sysbuild`, `boards/common/ble_ota.conf`
  auto-included; a board opts out with `ble_ota: false` in `zephcore.yml`). The SMP service is registered only while an OTA
  window is open (`start ota` or the UI's DFU entry, 600 s, held open while an upload runs; `stop ota` closes it), so the boot
  GATT table is unchanged; it needs a passkey-bonded link. Payload: `<board>-update.bin` via nRF Connect Device Manager;
  MCUboot copies it on the client's reset. 1 KB x 4 SMP buffers, progressive erase. ~7.5 KB DRAM. ([ADR 0011](adr/0011-esp32-companion-ble-ota.md))
  While the window is open the companion parks SOS (a live one is cancelled), Fall, Tracking, Nav and GPS on the mesh
  thread (`MESH_EVENT_BLE_OTA`), and the low-battery auto-shutdown holds off; a closed window restores Fall and GPS.

Companion transports, as upstream's `companion_radio`: each is a `BaseSerialInterface`
(`adapters/transport/CompanionInterfaces.h`) registered in one `MultiSerialInterface`, so
BLE, USB/UART and TCP can all be connected at once; every connected client gets every
frame (a reply to one app also reaches the other).

- **`adapters/ble/ZephyrBLE.cpp`** (+ `ble_gatt_layout.cpp`, `ble_dfu.cpp`): BLE NUS. Blocks ESP32 light sleep from
  connect until the link is encrypted (pairing does not survive sleep); an encrypted link and advertising do not
  block it.
- **`adapters/usb/ZephyrCompanionUSB.cpp`**: USB CDC-ACM, or a plain UART with a `zephcore,companion-uart` chosen node, with the text CLI (a line holds up to 255 characters, as on every other role's USB CLI, so `set prv.key` with its 128 hex digits fits). Companion builds automatically select the UART backend when that chosen node exists and no native USB OTG companion is declared. This is the Heltec V3 USB-C/CP2102 path; console and shell are removed from the UART by `serial_companion.conf` so they cannot steal its IRQ callbacks.
- **`adapters/transport/TcpCompanionTransport.c`**: TCP (port 5000, MeshCore `SerialWifiInterface` framing) on native Linux and on WiFi companions (`app/CompanionWifi.cpp`, `capabilities: wifi: true`)
- **`adapters/transport/frame_txq.c`**: the TX queue BLE and TCP share (congestion, overflow slot, lossless replies)

---

## 8. UI Subsystem

### 8.1 Architecture

Event-driven, no dedicated thread.

Two UI frontends share the same plumbing (`helpers/ui/`: display, buzzer, multi-tap input filter, mesh action queue, clock-source tag `time_sync.c`, `ui_radio_state.h`, `telemetry_text.cpp`):

- **Button UI** (`helpers/ui-button/`): single-button page cycler — most boards, every role. Renders on the system work queue; changes mesh state only through `ui_mesh_actions` (posted, applied on the main thread).
- **Joystick UI** (`helpers/ui-joystick/`): 5-way joystick / keypad menu UI, companion only (Wio Tracker L1, Wio L1 1W, GAT562-30S, ThinkNode M9). Keys go through a queue to `JoystickUITask::loop()` **on the main thread**, so its direct `CompanionMesh` calls (through `getMesh()`) are safe. `screens/repeater_admin.cpp` is the remote admin screen.

Both splash implementations preserve the ShadoW overlay: ZephCore logo,
`MeshCore on Zephyr`, `FIRMWARE_DISPLAY_VERSION` (`v<major>.<minor>.<patch>`, plus ` OTA` when the image has BLE or WiFi OTA) on its own line immediately before
the build date, and bottom-anchored
`Tuned by ShadoW`. The button and joystick paths are separate and must both be
checked during an upstream rebase.

Battery percentage on both UIs is the board's own (`ZephyrBoard::getBattPercent()`: discharge curve, or the fuel gauge). Low-battery policy is not UI: see `app/PowerPolicy.cpp` (the UI only draws `ui_show_low_battery()`). The heartbeat suppresses its three-pulse low-battery warning while the board reports external power; charging nodes keep the normal one-pulse heartbeat. A board with a `low-battery-led` alias (ThinkNode M3, XIAO nRF52840, ThinkNode M6, MeshTracker X1; T-ECHO has its own scheme) shows the charge level on it in red series while on external power and a full cell as a solid heartbeat LED; the alias may name the heartbeat LED itself (M6), and then both share one pin and one write; the charge indication ignores `leds off` (the heartbeat cycle keeps running unlit under it on these boards); USB presence comes from `charge-usb-detect` when the board has it, otherwise from the board's power-source provider. With a `charge-active` alias (the charger's status output, MeshTracker X1) the cell is full when the charger has released it and the curve reads 90% or more, instead of at 100% by voltage alone. A companion board with `rgb-red`, `rgb-green` and `rgb-blue` PWM aliases (`CONFIG_ZEPHCORE_UI_RGB_LED`: ThinkNode M3, MeshTracker X1, T-ECHO, XIAO nRF52840) sweeps the hues for 0.8 s on a new message (`helpers/rgb_wheel.h`, host-tested) and blinks amber for 0.2 s while messages are unread, as upstream on the X1; the PWM runs only then, and stopped it leaves the same pins to the GPIO LEDs.

```
Hardware buttons → Zephyr input subsystem → Longpress filter → Multi-tap filter
    → ui_input_cb() → page navigation / action dispatch → schedule_render()
        → render_work (50ms OLED / 200ms EPD debounce) → CFB framebuffer → display
```

A button board without a display (`CONFIG_ZEPHCORE_UI_DISPLAY` off: T1000-E, ThinkNode M3, the headless
repeaters) compiles `ui_task.c` for its gestures and LEDs only: no render, splash, NAV-refresh or double-press
timers, and the `ui_*` setters that only feed pages (radio, clock, GPS data, heard list, node name, bridge,
offgrid) have empty bodies. `struct ui_state` keeps for it only what the buttons read (`msg_count`,
`app_connected`, `gps_switch_*`, `buzzer_mode`, `leds_disabled`); the rest is under `CONFIG_ZEPHCORE_UI_DISPLAY`,
as are the GEO, waypoint and USB-presence pushes of the companion, the housekeeping tick's page data,
`ui_push_radio_state()`, and the mesh-thread actions only a screen raises (NAV save and GO!, BLE and offgrid
toggles, BLE OTA, the joystick UI's brightness, rotation, screen-off, wake-on-message, path-hash and GPS-duty
saves). `ZEPHCORE_UI_BACKLIGHT_DEFAULT_PCT` depends on the display.

Color TFT panels (T114, T096, Wireless Tracker) are wrapped as 1bpp displays for CFB via the `zephcore,mono-tft` shim (`display_mono_tft.c`).

E-paper (SSD16xx): the auto-off keeps the image and puts the controller in deep sleep (`ssd16xx_deep_sleep()`, patch 0009); a frame drawn while off wakes it and it sleeps again after. Upstream's `GxEPDDisplay::turnOff()` hibernate (#3793).

Companion groups. The companion posts on its own to three groups, each a `struct companion_group` in
`main_companion.cpp` over its prefs (name, private flag, key hex): tracking (`tracking.*`, default `#tracks`),
SOS (`sos.*`, default `#sos`: SOS, fall alarm, their cancel and waiting notices) and alerts (`alerts.*`, default
`#zephcore`: the auto-shutdown message). `companion_group_cli()` serves `get/set <cmd>.group|.group.key|.private`
and `<cmd> join [<slip>|y]` for all three; `<cmd> join y` binds the group, sets its `GROUP_ANNOUNCE_*` bit in
`prefs.group_announce` and reboots, and `companion_group_announce_process()` on the housekeeping tick hands
the group's slip to vContact once the node is back (never to the group), then clears the bit.

### 8.2 Pages (Button UI)

**Repeater and room server** (`ZEPHCORE_UI_SERVER`, `helpers/ui/ui_task.h`): Status, Radio, Backlight
(boards with a frontlight supply), LEDs (boards with an LED), OTA on nRF52 (see below), DFU on nRF52 and ESP32-S3, and Shutdown last (a double press runs
`start dfu`; where the board can tell USB from battery, `ui_external_power_known()`, the page without USB shows
`Подключи USB-кабель` under `DFU MODE` and takes no press (`ui_pages_dfu_needs_usb()`), repainted when the housekeeping tick's
`ui_set_external_power()` sees the power change; the joystick UI refuses the confirm with an alert; the
external-power provider is registered only where `hasUsbPowerDetect()`); OTA (`UI_UPDATE_OTA`) runs `start ota` on a double press,
no USB needed; a bridge adds Bridge and Bridge info after Radio. Everything a companion owns is not
compiled in: the messages, feed and quick-reply code (and the `ui_state` they need), the SOS, tracking,
NAV, off-grid, Bluetooth, WiFi and buzzer-mode pages and their key actions, the SOS hold gesture and the
Doom easter egg. The button UI of these roles still reaches the mesh only through posted requests: 5 taps
send a flood advert, the GPS tap and switch run `gps on|off`, the DFU page runs `start dfu`, the OTA page `start ota`; all are
applied on the main thread (`MESH_EVENT_UI_ACTION` in `server_main_common.cpp`).

**Companion** (up to 18 pages): Messages, Public, Recent, Radio, Traffic,
Bluetooth, WiFi (WiFi companion builds only), Advert, GPS, Tracking, NAV, GEO (GPS boards; right after NAV: the
geofence toggle, radius, centre and the zone the last fresh fix puts the node in, pushed by
`companion_geo_ui_update()` on every fix and change — a distance alone repaints only that page; a press toggles
geo, a hold — the NAV page's hold — saves the centre through the point-save pipeline as `set geo.center`,
`ui_set_geo_save()` showing its progress; both UIs take `ui_set_geofence()`/`ui_set_geo_save()` from
`ui_task.h` — the joystick UI keeps a snapshot for its Tools -> Geofence screen, a build without a display compiles the calls out), SOS,
Buzzer (if buzzer present; a watch, `UI_WATCH`, has it as CLOCK -> Alerts), Backlight (e-paper
frontlight boards; CLOCK on a watch),
LEDs (boards with an LED), Sensors, Offgrid, DFU (nRF52: reboot to the
BLE DFU bootloader; ESP32 BLE OTA builds: open the BLE OTA window; absent
elsewhere), Shutdown. On a watch (`UI_WATCH`, the clock face below) there is no Messages page: the face shows what it did, and
the first page is Public (the splash hands off there). Manual shutdown renders `ВЫКЛЮЧЕНО` (centred by `mc_display_text_cols()`, UTF-8 characters) before entering the
shared power-off path; e-paper retains the final frame.

With `CONFIG_ZEPHCORE_UI_CLOCK_FACE` (set for the companion of a board with `CONFIG_ZEPHCORE_WATCH`: ThinkNode M1, M5, M8, LilyGo T-Echo;
repeaters and room servers have no face) a **clock face** covers the page after `clock.timeout`
seconds without a press (`clock_timeout_s`, 5..300 from the CLI; 0, `off`, the default, means no face; applied at boot): local `HH:MM`
in the 6x8 font magnified to the panel (`mc_display_text_scaled()`) — with `clock.format 12`, `H:MM`
(`ui_format_12h()`) and `AM`/`PM` on the row above, flush with the digits' right; above it, under the top row, an envelope with the
count of messages waiting for the app (companion, only while there are any; its row is kept), under it the
sunrise at the left edge and sunset at the right (an arrow up and down off a horizon, `face_sun_draw()`, half a row gap
above the uptime's row) on today's local date at the node's
`node_lat`/`node_lon` (`ui_set_face_position()`, pushed by the companion housekeeping; `sun_times()` in
`helpers/sun_times.h`, the NOAA sunrise equation, host-tested against the almanac within 3 min), in the face's time
format, or `Полярный день` / `Полярная ночь`, with the uptime then on the bottom row, else the uptime in its place
(server roles, a node at 0,0), then the date `DD.MM.YYYY` (or `YYYY-MM-DD`, `date.format`) midway between that row
and the bottom row in the 6x8 font at 3x. The top row has on the left a battery icon,
terminal to the right, its inside filled to the charge from the left (`face_battery_draw()`, 30x13, 25 px at
100 %), followed by the percentage, and in the right corner an icon for each thing that is on: BLE (the rune
between dots while a BLE client is connected), tracking, geofence (`ui_set_geofence()`), navigation and the
GPS (the pin filled while there is a fix) with the satellites in the fix, no number at 0 (drawn as last pushed,
never a repaint of its own: it moves with the minute or any other redraw); no top bar or page dots. A new message count repaints the face silently with the display off, as it does the Messages page.
It is not a page: navigation is unchanged. On the face a press with the display off only lights it and a press
while it is lit takes the face down (both consumed like a wake, the delayed tap code included); on a two-button board with a
backlight (ThinkNode M1, M5) ENTER lights it and puts it out, the face staying, and the page key takes the face down at once, lit or not. Every other press restarts the wait. It does not
come up while navigation is active, nor over the NAV, STOPWATCH and TIMER pages (`clock_face_work_handler()`
re-arms the wait). While it is up, `ui_set_clock()` schedules a render when the minute turns
over, so it lags the minute by up to one clock push (companion housekeeping, 5 s). E-paper renders with the display off, so the face stays current after the auto-off
with the backlight off; other panels render only while on.

A rotary encoder (`gpio-qdec` node, `UI_HAS_WHEEL`, `INPUT_REL_WHEEL`: ThinkNode M8) steps once per detent and
flips the pages, the Public page included. There a short ENTER enters the list (`feed_focus`, the first row,
Public, highlighted; the hint reads "Нажми для выбора" / "Открыть / E - назад"); then the encoder, reversed (the
turn that pages forward walks up), walks the conversation list, the open conversation's pages
(`ui_chat_page_before()` towards the newest) and the quick-reply picker, and ENTER goes one level down as the
hold does elsewhere (`feed_enter()`: conversation, quick replies, the reply sent). The light key steps back up
(`feed_back()`: picker, conversation, out of the list) while the display is lit. A turn wakes the display and
takes the clock face down as a press does. One action button (`ENTER_FROM_HOLD`: LilyGo T-Echo) enters the list
the same way (`UI_FEED_FOCUS`), as it does the CLOCK menu: the hold enters it and then takes the highlighted row,
a tap steps the conversations, the open conversation's pages or the picker rows, and a double tap goes one level
up (`feed_back()`; on the picker it steps back up). Outside the list a tap and a double tap flip the pages.

On an encoder board (`UI_HAS_WHEEL`, as the Public page; ThinkNode M8) the NAV page is entered too: outside it the
encoder flips pages and a press or hold enters it (`nav_focus`; the page reads "Нажми для выбора"); inside, the
encoder walks the ten points round both ways (`mesh_wp_step()`, the detents adding up in `pending_wp_steps`), a
press confirms a pending save or runs GO!/STOP, the hold saves as before, and the light key leaves. A board
without an encoder keeps its NAV keys, except one action button (`ENTER_FROM_HOLD`: LilyGo T-Echo), which enters
it too (`UI_FEED_FOCUS`; "Держи - открыть"): the hold enters, then a tap walks the points, a double tap leaves,
a hold runs GO!/STOP and a 5 s hold saves. Entering pages — Public, NAV, and CLOCK's rows — hangs on `UI_HAS_WHEEL`;
which pages a watch has instead hangs on `UI_WATCH`.

An **update key** is a board's long-press code `INPUT_KEY_U` (ThinkNode M1: the page button held 1 s, a
`zephyr,input-longpress` node beside its multi-tap): on external power it reboots into the UF2 bootloader as
`start dfu` does, on battery it does nothing; the page flip of the release is not reached on USB.
A **light key** (`INPUT_KEY_L`, ThinkNode M8 button E) only lights the display and backlight for the auto-off
interval (`mc_display_on()`), the clock face included, which stays up; on the face a press while lit puts the light
out (`mc_display_auto_off_now()`). Held 1 s (the M3 and T1000-E long press)
on external power (`ui_external_power_present()`) it reboots into the UF2 bootloader as `start dfu` does
(`light_hold_handler()`, `CONFIG_ZEPHCORE_CLI_DFU`). That bootloader stays up with no timeout once the host mounts
its drive; on the M8 it is left by ejecting the drive, one RESET press, or unplugging USB and plugging it back in
with E held (eject and replug come from `tools/bootloader_thinknode_m8/dfu-exit.patch`;
Adafruit/OTAFIX 0.9.2 ignores an eject).

On a watch (`UI_WATCH`: a companion with `CONFIG_ZEPHCORE_UI_CLOCK_FACE`; the ThinkNode M1, M5, M8, LilyGo T-Echo) a **CLOCK** page takes
the Backlight page's place, the clock face the Messages page's and CLOCK -> Alerts the Buzzer page's. It nests as the Public page does: ENTER goes from
the page into its sections (`clk_level` 1: Watchface, Backlight, Format, and Alerts on a board with a buzzer), into a
section's settings (level 2, `clk_sec`),
and then steps the highlighted setting; the encoder walks the rows, the light key goes back up (onto the section it
left). Without an encoder (`!UI_HAS_WHEEL`) the CLOCK, TIMER and STOPWATCH pages measure ENTER as the feed does
(`enter_measured_page()`): on an entered level a short press steps the rows after `FEED_DOUBLE_MS`, a second inside
it goes a level up (`menu_tap()`), a hold of `HOME_HOLD_MS` is the ENTER above; on STOPWATCH the short press
starts/pauses and the hold resets (`UI_MENU_TAPS`). With one action button (`ENTER_FROM_HOLD`) the hold is ENTER, a
tap (KEY_1) steps an entered level and a double tap (`one_button_double_tap()`) goes a level up. On a watch the
MESSAGES page is listed but shown only while `clock.timeout` is off (`page_shown()`). Watchface holds Timeout, the clock face delay (`clock.timeout`, `stepClockFaceTimeout()`: off, 5, 10, 15, 20, 30,
45, 60, 120, 300 s, `mesh_clock_face_timeout_step()`). Alerts is the Buzzer page moved here (that page leaves the watch's menu): Buzzer, On (audible) or Off, a press toggling
the two whatever motor the board has (`action_buzzer_set()`, the page's own path: confirmation melody, saved).
Format holds Time (`clock.format`, `clock_12h`: 24h <-> 12h, `mesh_clock_format_toggle()`) and Date
(`date.format`, `date_iso`: dd.mm.YYYY <-> YYYY-mm-dd, `mesh_date_format_toggle()`, `ui_format_local_date()`). Backlight holds Brightness
(`stepBacklightLevel()`: 10 ... 100 % -> Off -> 10, Off being `bl off`), Timeout (`bl.timeout`, `stepBacklightWindow()`:
the lit window 3, 5, 10, 15, 20, 30, 60 s, kept in `bl_window_ms` while the backlight is off) and Charge (`bl.charge`).
The steps run on the mesh thread (`mesh_bl_timeout_toggle()`, `mesh_bl_window_step()`, `mesh_charge_light_step()`)
and are saved; the page reads its values back from the display layer (`mc_display_get_backlight_pct()`,
`mc_display_get_auto_off_window_ms()`, `mc_display_get_charge_light()`). The same settings are in a watch's `help clock` CLI group, after `sunset [on|off]` that every companion lists there
(`UI_WATCH` in `ui_task.h` gates them, in `CommonCLI` too, so the server roles have none; `steps` is in `help extra`):
`clock.format`
(`12|24`), `clock.snooze` (every board with the alarm clocks), `date.format` (`dd.mm.yyyy|yyyy-mm-dd`; the group lists no ranges in the app and remote help, which
would not fit 158 bytes with them), and
`clock.timeout` (the clock face delay, 5-300 s), while `bl [on|off]` and `bl.timeout`
stay on every board with a controllable backlight, `nightmode`, `night.start`/`night.end` and `bl.night` on every companion with one or a buzzer (the server roles have no night mode), and `bl.brightness` on every PWM one — the CLOCK page's Brightness has no CLI twin of its own: it is
`bl.brightness`.

The **Backlight** page and the `bl [on|off]` command are one switch
(`setBacklightEnabled()` in `helpers/NodePrefs.h`): off moves `bl_timeout_ms` into
`bl_window_ms` and stores `0`, on brings the window back (the board default when
none was kept). `0` means the backlight never lights, message blinks included.
Every role applies the stored `bl.timeout` at boot, right after the prefs load.
On joystick and keyboard UIs the screen-off setting sets the lit window only while the backlight is on: it never
re-lights a backlight that `bl off` switched off.

A backlight is a regulator (`disp_pwr_enable`) or a PWM channel (`disp_backlight_pwm`, a `pwm-leds` child,
ThinkNode M8); `MC_DISPLAY_HAS_BACKLIGHT` covers both. A PWM one lights at `bl.brightness` (`bl_brightness`,
1..100 %, default 100), and its Backlight page steps off -> 10 -> 20 ... 100 % -> off (`stepBacklightLevel()`),
on the companion's mesh thread and on the server roles' main thread (`UI_ACTION_BL_STEP`). A backlight without
PWM steps its page off -> 3 -> 5 -> 10 -> 15 -> 20 -> 30 -> 60 s -> off (`stepBacklightTimeout()`), the presets of
the CLOCK page's Timeout (`bl_window_next_s()`, `helpers/backlight_steps.h`); its hint names the next one. On a
watch the CLOCK page's Backlight row of such a backlight is `bl on|off` alone (`MESH_SETTING_BACKLIGHT`): the
window is the Timeout row's. The PWM needs an
instance of its own: channels of one instance share the period, which the buzzer changes.
`night.start` .. `night.end` (`night_start_min`, `night_end_min`, local minutes) is the night of
night mode (`nightmode`, `night_mode`). It lives in `led_gate.c` (`zephcore_night_*()`), on every companion with a buzzer
or a controllable backlight (`ZEPHCORE_HAS_NIGHT`, `led_gate.h`), T1000-E included; the repeater and the room
server have none: with it on, in the night
`zephcore_night_active()` keeps `ZephyrBoard`'s TX/RX flash dark and makes `buzzer_is_quiet()` true (the hourly
chime too, and the vibration but for the alarms, SOS and `findme`; `buzzer_play_force()` still sounds), and `display.c`, told through
`zephcore_night_changed()`, lights a PWM backlight at `bl.night` (`bl_night`, 1..100 %, default 10) instead of
`bl.brightness` and keeps the message blink and the charge light dark. The rule is `ui_night_now()`
(`ui_timezone.c`, host-tested): it wraps midnight when
the end is earlier, start equal to end is no night, and a clock that is not set is day. The window is
checked against each clock push (`zephcore_night_clock()`, next to `ui_set_clock()` in the companion loop),
so it switches up to one push late. External power appearing lights a dark display for 5 s (`ui_set_external_power()`;
the companion gets USB power edges at once from `zephcore_usbd_set_vbus_cb()`, servers and the charger-pin boards on
the housekeeping tick), where the board can see it. With `CONFIG_ZEPHCORE_UI_CHARGE_BREATH` (ThinkNode M8, which has no charge LED),
while on external power (`ui_external_power_present()`, polled next to the clock push, full charge included) a
PWM backlight **breathes** (on by default where there is a PWM backlight and no LED — none of `ZEPHCORE_HAS_LEDS`'s
aliases —, every role; `bl.charge` in the `light` help) with the display off (`mc_display_backlight_breathe()`): 0 -> `bl.brightness`
-> 0 along a squared smoothstep in 40 ms steps, 2.4 s each way, held 1 s at the top and 1 s dark at the bottom. `bl.charge` (`charge_light` in prefs,
`chg_light` in `prefs.json`, `mc_display_set_charge_light()`) picks breathing (`fade`, the default), lit at
`bl.brightness` (`on`) or dark (`off`); the CLOCK page's Charge and the light key with the display off on external
power (`mc_display_charge_light_active()`) step it on the mesh thread (`mesh_charge_light_step()`) and save it. Not
while the backlight is switched off or outside
the window; the display coming on takes it over (`breath_lock`), the auto-off hands it back, and
`mc_display_off()` (power-off) ends it dark. In the remote help the backlight lines are `help light`, reached from the
last line of `ui` on the server roles (their group list is full) and listed among the groups on the companion.

The **Messages** page is the status it has always been — message count,
link state, offgrid and uptime. The **Public** page holds the conversation
list and the feed under it: the list until a hold opens a conversation,
then that conversation's messages; a hold inside one opens the quick-reply
picker, and a double press walks back out to the list.

The list runs `Public` first, then the open channels (the well-known
key), the `#` channels, the private groups, the rooms and the direct
chats — each block alphabetical — and only nodes that can answer
(`ADV_TYPE_CHAT` and `ADV_TYPE_ROOM`); repeaters and sensors advertise
into the list otherwise. Each row is `Name (unread)` with the count
dropped at zero and a marker naming what is private: `[G]` a group,
`[R]` a room — a direct chat is just its name. The selected
row is a solid band. The bottom row reads `Держи - открыть`.
A channel or contact the app deletes (`CMD_SET_CHANNEL` with another or an empty name, `CMD_REMOVE_CONTACT`)
leaves the list at once with its messages (`ui_forget_chat`, `ui_chat_remove` in `UiFeed.h`); an open conversation
closes when the list shrinks. The list lives in RAM and is seeded at boot from the channels and the chat/room contacts.

Gestures on that page:

| | list | chat | quick replies | any other page |
|---|---|---|---|---|
| page key, one press | next screen | next screen | next screen | next screen |
| page key, two presses | previous screen | previous screen | previous screen | previous screen |
| action, one press | next conversation | next messages | next row | the page's action |
| action, second press | previous conversation | back to the list | previous row | — |
| action, hold | open the conversation | open the quick replies | take the row | the page's hold |

The page keys never touch the list: they are the screen flip and taking
them over for the list made the pages unreachable.

The quick-reply picker sits over the open conversation: the
conversation's name centred above the non-empty presets in slot order
with a centred `Отмена` last. The walk starts on `Отмена`; one press
steps down the rows, a second press steps back up, and a hold takes the
row — a preset goes into the conversation like any other message,
`Отмена` only closes the picker. A preset past the panel is cut at a
word and marked `...`. The presets live in `NodePrefs.quick_reply` (seven
slots of 30 characters) and are set over the `reply` CLI group.

A channel message reads as its head line and the text below it —
`+1d 13:02 Nick` banded like a list row, then the message. The head line
carries the time as `HH:MM` today, `+1d HH:MM` yesterday, `DD.MM HH:MM`
any earlier day. An own message wears the same head with `Я` in place of
the sender and its outcome right-aligned at the row's end: `+3`
neighbours repeated it, `x` nobody heard it, and a direct message is
only delivered (`+`) or not (`x`) — no counts there. Every head row
reads inset by a column at both ends. The same outcome reaches the phone-app mirror as
`(>>✓) `/`(>>✗) ` for a direct message and `(>>N) ` with the neighbour
count for a channel one. A direct
chat keeps the time and the text on one line, the time inverted inside a
column's inset so one message does not run into the next. Both are cut to the panel
width rather than wrapped onto each other. A message that carries map
links keeps the coordinates, one pair per line; a tracking report keeps
its speed and sector ahead of the first pair, without its pictographs
(`12км/ч СВ 55.75580,37.61730`). A nickname keeps no
pictograph — including one inside an `@[...]` reply quote, which would
otherwise reach the panel as a bare `. ` before the name; the bitmap font
carries the Russian alphabet in slots 128-193
and borrows the Latin glyph for the twenty-one letters drawn like one
(`UiFeed.h`, `display_charset.h`).

Each conversation keeps its own ten-message ring (`CONFIG_ZEPHCORE_UI_CHAT_MSGS`,
twelve conversations, `CONFIG_ZEPHCORE_UI_CHAT_COUNT`), so a busy channel cannot
wash a quiet one out of the buffer. The action button pages the conversation
after a beat and a second press inside that window walks back. Long lines wrap
at the display width without splitting a UTF-8 sequence and spill onto the
next page; the bitmap font carries the Russian alphabet in slots 128-193,
borrows the Latin glyph for the twenty-one letters that are drawn like one,
and keeps Latin-1 A circumflex..y diaeresis in 194-255 (`UiFeed.h`,
`display_charset.h`). A message arriving while the viewer reads older pages
lands in the ring and the feed jumps to it at once: the ring is only a
few messages deep, and a page being read can be evicted before any held
redraw would reach it.

Connection state on these pages: "an app is connected" (`UI_EVENT_APP_CONNECTED` / `_DISCONNECTED`, any transport) gates the message melody (not its vibration), the message LED flash and the "Connected" line; which transport it is comes from `ui_set_link_transports()` (`UI_LINK_BLE` / `_USB` / `_TCP`, pushed by `process_link_change()` on every link edge). The Messages badge names the transport; the Bluetooth page says "Connected" only for a BLE client. The WiFi page shows the persisted on/off state, station state, SSID, the endpoint as `IPv4:port`, and whether an app is on the socket; there is no separate port row. ENTER toggles `prefs.wifi_enabled`, saves it on the main thread and cold-reboots because the WiFi stack is a boot-time composition. Runtime state is pushed every housekeeping tick by `companion_wifi_ui_refresh()` through `ui_set_wifi()` (redraws only on a change, e-paper included). The joystick UI exposes the same toggle and details under System > Info > WiFi (`WifiScreen`) on WiFi companion builds (ThinkNode M9); elsewhere its hooks are no-ops. WiFi companion builds expose their WiFi settings as a separate `wifi` help group in both BLE and local USB CLI.

A board with the `gps-switch` devicetree alias uses that physical switch as
the authoritative GPS startup state. The GPS page shows `GPS switch: off`
while it is open instead of misreporting the powered-down receiver as absent.
The input event updates the page immediately and queues the actual GPS change
on the main thread. Every GPS enable/disable completion pushes both the enabled
flag and the current `OFF`/`ACQUIRING`/`STANDBY` state, then explicitly requests
a redraw. This is shared by button, joystick and e-paper display paths.

**Repeater** (3 pages): Status, Radio, Shutdown

### 8.2.1 Renderer Split (mono / color)

Pages whose color layout genuinely diverges from the mono layout are split into
dedicated renderers behind a compile-time seam, instead of branching on
capability inline (and never into per-board renderer files):

```
render_<page>_mono()             — mono / tiny / e-ink layout (always compiled)
render_<page>_color()            — RGB565 layout, wrapped in
                                   #if MC_DISPLAY_COLOR_PANEL
render_<page>()                  — thin dispatcher:
                                     #if MC_DISPLAY_COLOR_PANEL
                                     if (mc_display_has_color()) { _color(); return; }
                                     #endif
                                     _mono();
```

`MC_DISPLAY_COLOR_PANEL` is defined (in `display.h`) only when a `tft` node
exists in devicetree. On a mono/e-ink board the color bodies — and every
color-only helper they reference (`draw_activity_graph`, `use_compact_color_home`,
the `activity_*` buffers, …) — are dropped at compile time, so color rendering
costs zero flash/RAM there. Adding a new color board reuses `_color`; it must
never fork a board-specific renderer.

Pages with a **shared** flow that only tints per-row (Recent, GPS, Sensors,
Status) stay as single functions with inline `if (mc_display_has_color())` —
that already is the "one layout, colored" ideal, and the color branch
dead-code-eliminates on mono via the constant-false `mc_display_has_color()`.
Split pages: Messages, Radio, Traffic, Bluetooth, WiFi, Advert, LEDs, Offgrid,
DFU, Shutdown.

### 8.3 Multi-Tap Input

Single button; tap-count → key-code mapping comes from the board's devicetree `tap-codes` (up to 6). A board
without a screen:
- 1 tap → Page next
- 2 taps → LED heartbeat toggle
- 3 taps → Notification mode (sound+vibrate → vibrate → silent → sound → …; boards with no motor fall back to a plain on/off toggle)
- 4 taps → GPS toggle
- 5 taps → Flood advert (immediate, no delay)

A board with a screen has only `<KEY_1 KEY_LEFT>`: 1 tap → page next, 2 taps → page previous / back. The LEDs,
the sound, GPS, tracking and advert are its pages' (LEDS, BUZZER, GPS, TRACKING, ADVERT) or its menu's; a hardware
GPS switch (`INPUT_KEY_G`, ThinkNode M1/M5) is not a tap.

The headless SOS/advert gesture is a capability selected by
`CONFIG_ZEPHCORE_HEADLESS_SOS_ADVERT_GESTURE`, currently enabled on the T1000-E,
ThinkNode M3 and MeshTracker X1 profiles. A single tap normally opens the three-second action/SOS
hold window. On M3-MAMA its expiry toggles Tracking instead of sending Advert,
while a two-tap gesture sends Advert. Holding after the first short press still
starts SOS. Feedback remains action-bound. While a manual SOS is waiting for
GPS, the single-tap gesture instead queues a main-thread cancel, restores the previous
GPS state, plays the forced Fall-cancellation tone and sends `❌ SOS отменён`
to `#sos`; the gesture is consumed and cannot also run its delayed action. Fall
acknowledgement remains a separate forced-alarm path.

Speech (`voice_clock.c`, experimental, off by default, `boards/common/voice_clock.conf`) plays recorded Russian words,
IMA ADPCM, by EasyDMA on `pwm3`, which takes the buzzer's pin for the phrase, so it needs `pwm3` free.
`CONFIG_ZEPHCORE_UI_VOICE` makes the hourly chime say the hour (`buzzer_play_chime()`), about 110 KB of flash; a watch
gets the Время голосом row in Оповещения. `CONFIG_ZEPHCORE_UI_VOICE_CLOCK`, on with it on a headless SOS/advert board,
adds the rest of the words (another 110 KB): the charge in percent when external power appears or, 3 s later, goes
(`buzzer_say_charge()`; not when muted, at night or over another sound), the single tap speaks the local time instead of sending the advert, and
`buzzer_play_toggle()` confirms tracking, sound, LEDs and GPS in words instead of beeps, on the main thread after the
settings are saved, as a flash write would break up the speech. On M3-MAMA the single tap stays Tracking and two taps
say the time instead of sending the advert. A melody or the next press ends the phrase. `voice off` (prefs `voice`, on by
default) brings back the beeps and the advert at runtime.

Boards with a display also map a 1 s hold to `KEY_ENTER` (a `zephyr,input-longpress` filter), which runs the item on
the page. On the SOS page, ENTER starts a manual SOS or cancels one while it is
waiting for GPS; cancellation uses the same main-thread action, GPS restoration,
forced cancellation tone and `#sos` message as the headless gesture. Offgrid,
DFU and Power Off act on a second ENTER inside `CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS`. The default
of 500 ms is for a direct-tap ENTER; a board whose ENTER is a long press must set 3000 in its `board.conf`, or the
confirmation can never be given.

On the first page the action key of the two-button boards runs the SOS pair: a short press arms a 3 s window
without a tone, and the hold inside it starts the SOS (a bare hold arms one too). A running manual SOS owns the
short press as its cancel; the button takes the pending flag as it queues the cancel, so the next press arms the
pair again instead of counting as a second cancel, and the action batch runs a cancel before a request queued
behind it. A board with the clock face has no first (Messages) page, so no SOS pair: its SOS is the SOS page.

### 8.4 Buzzer and vibration

Non-blocking RTTTL parser on dedicated work queue. Predefined melodies for startup, shutdown, messages, ACKs. 2-second safety watchdog auto-silences on work queue stall.

Boards with a vibration motor also vibrate on every notification: a DRV2605 (`ti,drv2605`, MeshTracker X1) or a motor on a PWM pin (the `vibration-motor` alias, T-Impulse Plus, which has no buzzer: its melodies run silently and the mode is on or off). The effects are the same on both (`helpers/ui/haptic.c`) — `buzzer_play()` one click, a new message (`buzzer_play_msg()`) one second, an app connected or not, a cancelled SOS or fall alarm (`buzzer_play_canceled()`) and `geo off` and `nav stop` one second, the button shutdown two of one second (the power-off waits for them), arrival, wrong way and a saved point three clicks (`buzzer_play_with()`), the hourly chime two clicks, a multi-tap action (`buzzer_play_toggle()`) as many clicks as its taps (2 tracking, 3 notification mode, 4 LEDs, 5 GPS), a pause, then a click for on or one second for off. The long tunes (`buzzer_play_tune()`: alarms, the timer, `findme`) drive the motor on their beat, past the mode: a click per note, a note of 500 ms or more held to 80 ms before its end, rests still. `findme`, an alarm and the timer light each note too (`ui_led_beat()`): the RGB LED in the next of eight hues, `led0` and `led1` in turn, or a lone heartbeat LED, and with it the backlight (for `findme` a PWM one at full brightness, whatever `bl` or `bl.night` say), past `leds off`, night mode, `bl off` and the charge and low-battery lights, which return a second after the last note. A companion with a backlight and no buzzer or motor (T-Echo, T114) builds the player too (`CONFIG_ZEPHCORE_UI_TUNE`): `findme` runs silently, on the lights alone. A key press ends `findme` and does nothing else: `buzzer_tune_input()` takes that press and the codes the input filters make of it (`helpers/tune_key.h`). An SOS (`buzzer_play_sos()`) is a click when it starts and two of one second when its final message is on the air. Where the buzzer is silent for a low battery the motor is too, and in night mode only the alarms, SOS and `findme` vibrate. `vibro` (`NodePrefs::vibro`) scales every effect: 25, 60 or 100 % of the DRV2605's rated and overdrive voltage (`drv2605_set_drive_level()`, patch 0023), or the PWM duty. The DRV2605 runs in closed loop, tracking the LRA's resonance. The two outputs share one setting, the notification mode, which lives in `helpers/buzzer_gate.c` (always linked, same pattern as `led_gate.c`, so the CLI resolves its symbols on boards that compile no buzzer). `buzz on|off|vibrate|sound` (modes 1, 0, 2 and 3; the last two listed in `help` only with a motor, `ZEPHCORE_HAS_HAPTIC`) and the 3-tap button action drive it:

| Mode | Name | Buzzer | Motor |
|------|------|--------|-------|
| 0 | silent | - | - |
| 1 | sound+vib | yes | yes |
| 2 | vibrate | - | yes |
| 3 | sound | yes | - |

Modes 2 and 3 are rejected on boards with no motor, where they would be indistinguishable from 0 and 1. The setting persists in the existing `buzzer_quiet` prefs byte — 0 and 1 keep their original meaning, 2 and 3 are new and read as "quiet" by older firmware, so a downgrade silences a node left on sound-only.

### 8.5 Doom Easter Egg

Wolf3D-style raycaster on OLED: textured walls, 2 enemy types, shooting, HUD. Bypasses CFB, writes directly to display. ~1.7KB RAM, ~5KB flash. Enabled via `CONFIG_ZEPHCORE_EASTER_EGG_DOOM`. Button UI: triple-press ENTER on Messages page. Joystick UI: Tools menu → "Doom".

---

## 9. Build System

### 9.1 Config Layering

```
prj.conf (base: console; production defaults — LOG=n, ASSERT=n)
  → boards/common/zephcore_common.conf (ALL boards: BLE, crypto, FS, LoRa, sensors)
    → boards/common/<platform>_common.conf (nrf52/esp32/nrf54l/mg24 specifics)
      → boards/<mcu>/<board>/board.conf (board-specific pins, features)
        → [optional] repeater.conf, debug.conf (user extras, LAST = highest priority)
```

### 9.2 Key Kconfig Choices

- **Role**: `ZEPHCORE_ROLE_COMPANION` (default) vs `ZEPHCORE_ROLE_REPEATER` vs `ZEPHCORE_ROLE_ROOM_SERVER` vs `ZEPHCORE_ROLE_OBSERVER` vs `ZEPHCORE_ROLE_KISS_MODEM` (selected via `repeater.conf` / `room_server.conf` / `observer.conf` / `kiss_modem.conf`)
- **Radio**: `ZEPHCORE_RADIO_NATIVE` (SX126x, default) vs `ZEPHCORE_RADIO_LR1110` vs `ZEPHCORE_RADIO_LR2021` vs `ZEPHCORE_RADIO_SX127X`
- **Features**: Display, buzzer, buttons, multi-tap, Doom (auto-enabled from DT); PSRAM auto-enable from DT (`Kconfig.psram`)

### 9.3 Platform Notes

- **nRF52840**: Zephyr open-source BLE controller, UF2 bootloader, partial flash erase for BLE coexistence
- **nRF54L15**: Same BLE controller as nRF52, CMSIS-DAP via SAMD11 bridge, no native USB
- **nRF54LM20A** (the LR2021 EVK with a XIAO nRF54LM20A, its own board directory): built and flashed like the nRF54L15 (`--no-sysbuild`, CMSIS-DAP); source-only, no published firmware
- **ESP32-C3/C6/S3**: Espressif proprietary BLE blob, 32KB heap, asserts disabled (blob IRQ false positives); simple-boot by default, MCUboot only with `--sysbuild` (releases; WiFi OTA on repeaters, BLE OTA on companions)
- **ESP32 classic (PICO-D4)**: much smaller DRAM — contact/queue caps shrunk in `board.conf`; console/CLI on `uart0` (no native USB); DIO flash mode required (QIO bootloops)
- **EFR32MG24**: SiLabs proprietary BLE blob, 32KB heap, SEMAILBOX enabled for hardware TRNG/crypto entropy, ADC disabled (no battery divider), CMSIS-DAP via onboard SAMD11
- **STM32WL (LoRa-E5)**: no BLE, no USB device — companion protocol and CLI run over USART1; 64KB SRAM caps contacts/queues hard; TRNG entropy; single app partition, flash via SWD
- **Native Linux (`native_sim`)**: real SPI/GPIO via spidev + GPIO chardev; TCP companion transport; file-backed flash — see `LINUX_NATIVE.md`

### 9.4 Patches

Applied automatically at CMake configure time; a failed patch aborts the configure with the offending patch named.

| Patch | Risk | Purpose |
|-------|------|---------|
| 0001-lora-lr11xx-lr20xx-build | LOW | Registers the LR11xx and LR20xx drivers in the Zephyr LoRa build |
| 0003-lora-sx126x-native | **HIGH** | SX126x chip code on the shared operation handling: `lora_radio_ops` (DIO1 work queue, duty cycle, RX re-entry), CAD tables (symbol count encoded as `cadSymbolNum`), band RSSI/AGC calibration, PA/OCP tuning, errata, FEM, chip-level extension API; the ZephCore operations are in `patches/zephyr-new/.../sx126x_zc.c` |
| 0004-lora-sx127x-62k5-bandwidth | LOW | Adds 62.5 kHz bandwidth to the loramac-node backend |
| 0005-gnss-config-and-version-query | MEDIUM | Air530Z nav-rate config + `$PCAS06` version query; NMEA generic dump |
| 0006-blobs-py | LOW | Fix `west blobs fetch` KeyError |
| 0007-spi-gpio-native-linux | LOW | Wires native-Linux SPI/GPIO drivers into the Zephyr build |
| 0008-flash-sim-per-node-file | LOW | Flash simulator defaults to per-node settings file (native Linux) |
| 0009-display-ssd16xx-fill-ram-white | LOW | E-paper helpers: `ssd16xx_fill_ram_white()` (full-refresh-to-white anti-ghosting) and `ssd16xx_deep_sleep()` (deep sleep mode 1 when the screen goes off; the next display call wakes it with a hardware reset and reloads the profile, RAM kept) |
| 0010-uarte-pm-suspend-bounded-rxto-wait | MEDIUM | Bounds the nRF UARTE STOPRX/RXTO spin on PM suspend; unbounded upstream, wedges the mesh thread |
| 0019-usb-cdc-acm-poll-out-flush | MEDIUM | USB CDC ACM: a full TX buffer is handed to the stack from `poll_out()` and `fifo_fill()`, and only the current buffer counts as free space while the bus is suspended. Without it console bursts are cut at 64 bytes and a companion can hang on its first reply after boot |
| 0020-sensor-ina219-suspend-power-down | LOW | INA219 PM suspend writes power-down mode (6 uA typ) instead of ADC-off (0.7 mA typ) |
| 0021-lora-radio-hooks | **HIGH** | Hooks in upstream's shared LoRa operation handling (`lora_radio.c`) for the SX126x, LR11xx and LR20xx, and the build of `lora_radio_zc.c`: interrupt work queue per radio, exported op primitives, CAD op slot, microsecond duty-cycle periods, RX re-armed before the callback, failed receptions delivered (ADR 0016) |
| 0023-haptics-drv2605-drive-level | LOW | LRA in closed loop (resonance tracking), which upstream's driver turns off; `drv2605_set_drive_level()` for `vibro` |

**One patch per file.** No upstream file is touched by more than one patch, so
apply order is irrelevant and no patch can be anchored inside another's added
lines. Consolidated 2026-08-20 (15 → 9): `0002` folded into `0001`, and
`0011`–`0015` folded into `0003`, each keeping its rationale as a `== section ==`
in that patch's preamble. `0002` is a deliberate numbering gap. Add a new
sx126x fix by regenerating `0003`, never by stacking an `0016` on it — see
`WEST_UPDATE.md`.

New drivers in `patches/zephyr-new/` (LR11xx, LR20xx, the ZephCore operation layer `common/lora_radio_zc.c` and the SX126x part `sx126x_zc.c`, native-Linux SPI/GPIO, DTS bindings) are copied — not patched — into the Zephyr tree at configure time.

### 9.5 Flash Partition Layouts

ESP sysbuild packaging reads the app offset from the resolved devicetree's
`slot0_partition`, and flash mode/frequency from MCUboot's resolved
configuration. M5 uses slot0 at `0x20000`; Heltec V3 uses `0x10000`.

**nRF52840 SD v6**: SoftDevice 152KB → App 680KB → NVS 16KB → LFS 128KB → UF2 48KB
**nRF52840 SD v7**: SoftDevice 156KB → App 676KB → NVS 16KB → LFS 128KB → UF2 48KB
**ESP32 (4MB)**: Boot + App → LFS 192KB + NVS 16KB
**ESP32-S3 (8/16MB)**: Boot + App → LFS 384KB + NVS 16KB
**nRF54L15**: MCUboot 64KB → App 1272KB → LFS 92KB
**EFR32MG24**: MCUboot 48KB (reserved) → App 1344KB → LFS 144KB
**STM32WL**: App at flash origin → LFS (no bootloader)

---

## 10. Board Matrix

Build strings: `docs/supported_boards.md`. Flash methods: `docs/BUILDING.md`. Adding a board:
`zephcore/boards/example_board/README.md`.

| Board | SoC | Radio | GPS | Display | Notable extras |
|-------|-----|-------|-----|---------|----------------|
| RAK4631 / WisMesh Pocket | nRF52840 | SX1262 | u-blox MAX-7Q (opt) | WisBlock OLED (opt) | I2C sensors |
| RAK3401 1W | nRF52840 | SX1262+SKY66122 (30dBm) | u-blox MAX-7Q (opt) | - | I2C sensors; on a RAK4631 core, its onboard SX1262 is put to cold sleep at boot (`board_init.c`) |
| RAK WisMesh Tag | nRF52840 | SX1262 | AT6558R | - | Accelerometer, buzzer, multitap |
| T1000-E | nRF52840 | **LR1110** | AG3335 | - | Buzzer, button, multitap |
| SenseCAP MeshTracker X1 | nRF52840 | **LR2021** | AG3335M (L1+L5) | - | SPA06 barometer, DRV2605L vibration, YSN8900 RTC, QSPI 8MB, RGB LEDs, buzzer |
| ThinkNode M1 | nRF52840 | SX1262 | Air530Z | EPD 200x200 (SSD1681) | Clock face, buzzer, 2 buttons, I2C RTC, QSPI 2MB, RGB LEDs |
| ThinkNode M3 | nRF52840 | **LR1110** | Yes | - | Buzzer, 2 buttons, RGB LEDs, AHT10 (`aosong,aht10`) |
| ThinkNode M3-MAMA | nRF52840 | **LR1110** | Yes | - | M3 profile; 1 tap Tracking, 1 tap + hold SOS, 2 taps Advert |
| ThinkNode M6 | nRF52840 | SX1262 | L76K | - | QSPI, RGB LEDs |
| ThinkNode M8 | nRF52840 | SX1262 | AG3352Q | EPD 200x200 (SSD1681) | Watch: clock face, frontlight, buzzer, encoder + button, SC7A20 (fall), PCF8563 RTC, QSPI 2MB; source-only |
| Wio Tracker L1 | nRF52840 | SX1262 | L76K | OLED 128x64 (SH1106) | 5-way joystick UI, buzzer, QSPI 2MB |
| LilyGo T-Echo | nRF52840 | SX1262 (TCXO 1.8V) | L76K | EPD 1.54" (SSD1681) | Clock face, BME280, PCF8563 RTC, QSPI, touch-button backlight |
| Heltec T114 | nRF52840 | SX1262 | - | TFT 240x135 (ST7789V) | Screenless build via `no_display.conf` |
| Heltec Mesh Node T096 | nRF52840 | SX1262+KCT8103L PA | UC6580 | TFT 160x80 (ST7735S) | Button, LED, battery ADC |
| Ikoka Nano 30dBm | nRF52840 | SX1262+PA (30dBm) | - | - | RGB LEDs |
| GAT562 30S Mesh Kit | nRF52840 | SX1262+PA (1W) | Yes | OLED (SSD1306) | 5-way joystick, buzzer, solar |
| SenseCAP Solar | nRF52840 | SX1262 | L76K | - | QSPI, battery monitor |
| XIAO nRF52840 + Wio-SX1262 | nRF52840 | SX1262 | - | - | - |
| ProMicro SX1262 | nRF52840 | SX1262 (E22-900M30S) | Yes | - | Button, LED, battery ADC |
| muzi works R1 Neo | nRF52840 | SX1262 | Yes | - | Buzzer, button, RX8130CE RTC, latched-rail power-off |
| XIAO nRF54L15 | nRF54L15 | SX1262 | - | - | Contacts capped at 450 |
| Seeed LR2021 LoRa Plus EVK | nRF54L15 or nRF54LM20A | **LR2021** | - | - | Two board directories, one per XIAO; the nRF54LM20A one is source-only |
| XIAO ESP32-C3 | ESP32-C3 | SX1262 | - | - | Contacts capped at 300 |
| XIAO ESP32-C6 | ESP32-C6 | SX1262 | - | - | - |
| LilyGo TLoRa C6 | ESP32-C6 | SX1262 | - | - | - |
| XIAO ESP32-S3 | ESP32-S3 | SX1262 | - | - | 8MB flash, 8MB PSRAM |
| Station G2 | ESP32-S3 | SX1262+PA | UART GNSS | OLED (SH1106) | 16MB flash, 8MB PSRAM |
| Heltec V3 | ESP32-S3 | SX1262 | - | OLED (SSD1306) | Console on `uart0` |
| Heltec V4.2 / V4.3 | ESP32-S3 | SX1262+PA (GC1109 / KCT8103L) | - | OLED (SSD1306) | 16MB flash, 2MB PSRAM |
| Heltec V4-R8 | ESP32-S3R8 | SX1262+PA (KCT8103L) | L76K (optional) | OLED (SSD1306) | 16MB flash, 8MB octal PSRAM |
| Heltec Wireless Tracker | ESP32-S3 | SX1262 | UC6580 | TFT 160x80 (ST7735R) | - |
| LilyGo T-Beam v1.2 | ESP32 (PICO-D4) | SX1262 | Yes | - | AXP2101 PMU; contacts capped at 160 |
| TTGO LoRa32 | ESP32 (PICO-D4) | **SX1276** (loramac-node) | - | - | SX127x reference board |
| XIAO MG24 | EFR32MG24 | SX1262 | - | - | - |
| Seeed LoRa-E5 mini | STM32WL | STM32WL sub-GHz (SX1262-class) | - | - | UART companion/CLI; contacts capped at 24 |

Contact capacity is `CONFIG_ZEPHCORE_MAX_CONTACTS` (default 200) unless capped per-board as noted. Native-Linux presets (Femtofox, RAK6421) are `EXTRA_CONF_FILE` presets, not boards — see `LINUX_NATIVE.md`.

---

## 11. Packet Format Reference

### Wire Format

```
Byte 0: Header
  [1:0] Route type: 0=transport_flood, 1=flood, 2=direct, 3=transport_direct
  [5:2] Payload type (see table in §4.3)
  [7:6] Version (0=v1)

If transport route (bit 0 or both bits set):
  Bytes 1-4: transport_codes[2] (2x uint16_t LE)

Next byte: path_len
  [5:0] Hash count (number of hops)
  [7:6] Hash size mode (0→1B, 1→2B, 2→3B)

Next N bytes: path[] (hash_count × hash_size bytes)

Remaining bytes: payload (type-specific)
```

### Advert Payload

```
[32B pubkey] [4B timestamp LE] [64B Ed25519 signature] [0-32B app_data]

app_data format (AdvertDataHelpers):
  Byte 0: type(3:0) | flags(7:4)
    flags: bit4=lat/lon, bit5=feat1, bit6=feat2, bit7=name
  [optional 8B: lat(float) + lon(float)]
  [optional 2B: features1]
  [optional 2B: features2]
  [remaining: name string]
```

### Encrypted Datagram (REQ/RESPONSE/TXT_MSG)

```
[1B dest_hash] [1B src_hash] [encrypted_payload + 2B MAC]

encrypted_payload (after AES-128-ECB decrypt):
  For TXT_MSG: [4B timestamp] [1B txt_type] [text...]
    txt_type: 0=plain, 1=cli_data, 2=signed_plain
```

---

## 12. BLE Protocol Reference

### Frame Format

Raw binary over BLE NUS. Each frame: `[1B opcode] [payload...]`
Over USB CDC (and native-Linux TCP): framed with a length prefix — `[2B LE length] [1B opcode] [payload...]` (TCP additionally prefixes a `<`/`>` direction byte).

### Key Command Opcodes (phone → device)

The full set (~50 opcodes, `0x01`–`0x42`) is defined at the top of `app/CompanionMesh.cpp`; values match the Arduino MeshCore companion protocol. A sample:

| Opcode | Name | Payload |
|--------|------|---------|
| 0x01 | CMD_APP_START | app version + name (session start) |
| 0x02 | CMD_SEND_TXT_MSG | txt_type + attempt + timestamp + pubkey_prefix + text |
| 0x04 | CMD_GET_CONTACTS | [optional 4B `since` lastmod filter] |
| 0x05 / 0x06 | CMD_GET/SET_DEVICE_TIME | (none) / 4B epoch (later: step; earlier: slewed, ADR 0013; before the build day: ERR) |
| 0x07 | CMD_SEND_SELF_ADVERT | [optional type byte: flood/zero-hop] |
| 0x08 | CMD_SET_ADVERT_NAME | name string |
| 0x0A | CMD_SYNC_NEXT_MESSAGE | (none) — offline queue peek/confirm |
| 0x0B | CMD_SET_RADIO_PARAMS | freq + bw + sf + cr |
| 0x16 | CMD_DEVICE_QUERY | app target version |
| 0x21–0x23 | CMD_SIGN_START / DATA / FINISH | 3-phase Ed25519 signing (up to 8KB) |

### Push Notifications (device → phone, async)

Codes `0x80`–`0x90` (`PUSH_CODE_*` in `app/CompanionMesh.h`). Most used:

| Code | Name |
|------|------|
| 0x80 | PUSH_CODE_ADVERT |
| 0x81 | PUSH_CODE_PATH_UPDATED |
| 0x82 | PUSH_CODE_SEND_CONFIRMED |
| 0x83 | PUSH_CODE_MSG_WAITING |
| 0x8A | PUSH_CODE_NEW_ADVERT |

---

## 13. Data Storage

### File Paths

| Path | Content | Format |
|------|---------|--------|
| `/lfs/_main.id` | Node identity | 64B private key + 32B public key |
| `/lfs/prefs.json` | Companion preferences | `ConfigSerializer` text (upstream keys + `zc{}`); atomic replace |
| `/lfs/new_prefs` | Legacy companion preferences | 272B binary; read once to migrate, then kept for older firmware |
| `/lfs/contacts3` or `/ext/contacts3` | Contacts | 152B × N records |
| `/lfs/channels2` or `/ext/channels2` | Channels | 68B × N records |
| `/lfs/adv_blobs` or `/ext/adv_blobs` | Advert cache | Fixed-size blob records |
| `/lfs/repeater/_main.id`, `prefs.json` | Repeater/room-server/observer identity + prefs (KISS modem: identity only) | `prefs.json` as above; legacy 311B `prefs` kept after migration; atomic-replace writes |
| `/lfs/repeater/acl` | Client ACL | 136B × N records |
| `/lfs/repeater/regions2` | Region map | Header + 164B × N entries |
| `storage_partition` (NVS, 0xD0000 nRF52) | BLE bonds + Zephyr settings | NVS settings backend (≥1.16.2; old `/lfs/settings` file detected by self-heal) |

> **Roles are not interchangeable.** Each role formats the whole volume on its first boot if the
> volume holds no data for that role: the companion checks `/lfs/prefs.json` and `/lfs/new_prefs`
> (`ZephyrDataStore::hasPrefs()`), the repeater/room-server/observer/KISS modem check `/lfs/repeater/prefs.json`,
> `/lfs/repeater/prefs` and `/lfs/repeater/_main.id` (`RepeaterDataStore::hasRoleData()`). So flashing a repeater over
> a companion — or the reverse — erases the previous role's identity, prefs and contacts, plus
> `storage_partition` and QSPI. Export your identity before switching roles. The roles' files
> never overlap physically (one LittleFS volume, one allocator); the reason for the wipe is that
> they share 128 KB and the other role's data crowds out writes. Repeater, room server and
> observer share `/lfs/repeater/` and the same prefs layout, so switching among *those three*
> (or to the KISS modem, which keeps only the identity there) preserves the identity.

### Preferences (`prefs.json`)

Both roles store prefs as `prefs.json` through upstream MeshCore's `ConfigSerializer`
(`helpers/ConfigSerializer.{h,cpp}`, verbatim), as upstream has since v1.17.0. The mapping from
ZephCore's single `NodePrefs` struct is `helpers/PrefsJson.cpp`: fields whose meaning matches
upstream's use its keys and nesting (companion: `name`, `lat`, `lon`, `radio{}`, `gps{}`,
`repeat{disable}`, `comp{}`, `wifi{}`; servers: `name`, `pass`, `guest`, `owner`, `adv_int`,
`f_adv_int`, `lat`, `lon`, `radio{}`, `gps{}`, `repeat{}`, `room{}`, `power{}`), and ZephCore's own
settings live under `zc{}`. Unknown keys are ignored and missing keys keep their defaults, so
adding a field never shifts another. Writes are atomic (`.tmp`, sync, rename); a file that does not
parse falls back to the legacy file, then to defaults.

**Legacy binary files.** Firmware before `prefs.json` wrote field-by-field binary files: companion
`/lfs/new_prefs` (272 bytes) and servers `/lfs/repeater/prefs` (311 bytes; `leds_disabled` at 120
is magic-encoded `0xA0`/`0xA1`). `helpers/PrefsCodec.cpp` decodes both (no encoders),
pinned by host tests against offset tables in `tests/support/prefs_layout.h`. On the first boot without `prefs.json` the legacy file is decoded and
`prefs.json` written; the legacy file is **kept**, so a downgrade still boots with the settings as
they were at the upgrade. Byte maps: `memory/prefs-format.md`.

---

## 14. Key Call Flows

### 14.1 Receiving a LoRa Packet → Application

```
DIO1 interrupt → Zephyr lora driver → async RX callback
  → LoRaRadio::rxCallbackStatic() → SPSC ring buffer write → _rx_cb()
    → k_event_post(MESH_EVENT_LORA_RX) → main thread wakes
      → Dispatcher::loop() → checkRecv() → drain ring buffer
        → tryParsePacket() → score + airtime calc
          → flood: dedup + adaptive contention delay → queue for retransmit
          → direct: process immediately
            → Mesh::onRecvPacket() → decrypt → dispatch by type
              → BaseChatMesh::onPeerDataRecv() → onMessageRecv()
                → CompanionMesh: writeFrame() to phone or addToOfflineQueue()
```

### 14.2 Sending a Text Message

```
Phone sends CMD_SEND_TXT_MSG via BLE NUS
  → CompanionMesh::handleCmdFrame() → handleCmd<Name>()
    → BaseChatMesh::sendMessage(contact, text)
      → composeMsgPacket(): ECDH secret → AES encrypt → MAC
      → if contact has path: trySendDirect()
      → else: sendFlood()
        → Mesh::sendFlood() → mark seen → queue outbound
          → Dispatcher::checkSend() → CAD check → duty cycle check → LBT → startSendRaw()
```

### 14.3 Repeater Forwarding a Packet

```
Dispatcher::checkRecv() → Mesh::onRecvPacket()
  → flood packet, not for us
    → routeRecvPacket() → allowPacketForward()
      → RepeaterMesh checks: disable_fwd? flood_max? region filter? loop? list filter? twin guard? request limit?
        → if allowed: append self hash to path, ACTION_RETRANSMIT_DELAYED
          → re-queued outbound with priority = hop count
```

### 14.4 Noise Floor Calibration Cycle

```
main event loop (every 5s) → Dispatcher::maintenanceLoop()
  → radio->triggerNoiseFloorCalibrate(threshold)
    → guards: in RX? TX active? duty cycle? mid-receive?
    → read 8 RSSI samples, take median
    → seed, or median ≥ 6 dB below floor: sleep 10 ms, read 8 again, use that median
    → below thermal minimum for the BW: drop, retry soon
    → first sample: seed directly
    → warmup (<8 ticks): accept unconditionally, running mean
    → periodic bypass (every 16th): accept unconditionally
    → otherwise: reject if sample ≥ floor + 14dB
    → EMA: floor += round((sample - floor) / 8)
    → clamp [thermal minimum, -50] dBm
```

---

## 15. Watchdogs and Recovery Mechanisms

**There is no hardware watchdog.** No `CONFIG_WATCHDOG`, no `task_wdt`, no `wdt`
node enabled on any board — the `wdt` nodes visible in board `.dts` files are
inherited SoC definitions, and the `RTCWDT` references in the TTGO board configs
concern the ESP32 ROM bootloader's own watchdog, not something ZephCore arms.
The only consumer of the concept is the boot breadcrumb in `main_companion.cpp`,
which reports `RESET_WATCHDOG` in the "Restarted:" v-contact message (see
[6.2.1](#621-v-contact-loopback-admin-contact)). It reads the cause from
`zephcore_boot_reset_cause()` rather than from `hwinfo_get_reset_cause()`
directly: `helpers/boot_info.c` captures the register once at POST_KERNEL on
every role, logs it with its labels, and clears it where the platform
implements a clear, so a later reader sees the same cause instead of a
cleared register. nRF implements `hwinfo_clear_reset_cause()`;
ESP32 does not, so the weak stub returns `-ENOSYS` and nothing is cleared
there. That is harmless on ESP32, whose cause comes from `esp_reset_reason()`
and does not accumulate across boots, but the capture is what readers should
rely on rather than the register. Zephyr's ESP32 hwinfo driver returns 0 for
the reasons it has no case for; `boot_info` maps those itself (USB-Serial-JTAG
and JTAG resets, i.e. every esptool flash, to `DEBUG`; power glitch to
`BROWNOUT`; CPU lockup; eFuse error to `HARDWARE`).

Everything below is software: bounded stall detection in the layer that owns the
state machine. Each entry names what it recovers, because several are
deliberately diagnostic-only and recover nothing.

### 15.1 Named watchdogs

| Watchdog | Location | Period | Trigger → action |
|----------|----------|--------|------------------|
| SX126x parked-RX | `patches/zephyr-new/drivers/lora/native/sx126x/sx126x_zc.c` (`zc_dc_watchdog_handler`) | `2×(preamble+8)` symbols, floor 250 ms | Duty-cycle only. Two consecutive samples showing the chip parked in full RX after a false preamble detect → re-arm the DC cycle. Two-strike so a sighting can never fall inside one real packet's preamble→header gap and abort a live reception. Counted by `get dc.restarts`. |
| LR11xx wedge-recovery | `lr11xx_lora.c` (`lr11xx_wedge_watchdog_handler`, own `lr11xx_wedge` queue) | 3 s | DIO1 silent >12 s **and** BUSY continuously high for a 250 ms confirm poll → hardware reset + RX restart. See [5.4](#54-lr1110-driver-errata-workarounds). |
| Radio stall | `Dispatcher::maintenanceLoop()` | `RADIO_STALL_THRESHOLD_MS` (8 s) | Radio neither in RX nor mid-TX for the whole window → latch `ERR_EVENT_STARTRX_TIMEOUT`. **Diagnostic only.** The bit is surfaced everywhere: repeater/room-server `stats`, binary telemetry, MQTT uplink, and the companion's BLE device-status response. |
| Contact-dump stall | `main_companion.cpp` housekeeping | housekeeping tick | Dump active and the iterator cursor unmoved across a whole tick → re-post `MESH_EVENT_CONTACT_ITER`. The dump is pumped solely by the BLE/USB tx-idle callback, so one lost kick would strand it silently. |
| BLE advertising | `main_companion.cpp` housekeeping | housekeeping tick | Enabled, not connected, not advertising → `zephcore_ble_set_enabled(true)`. Covers transient `bt_le_adv_start` failure, which would otherwise leave the node undiscoverable until reboot. |
| BLE TX timeout | `ZephyrBLE.cpp` (`BLE_TX_TIMEOUT_MS`) | 2 s | `ble_tx_in_progress` set with no completion callback → clear the flag and proceed to the next TX. Sits 3 s inside the 5 s supervision timeout. |
| USB partial-input | `ZephyrCompanionUSB.cpp` (`USB_FRAME_TIMEOUT_MS`) | byte-driven | Mid-frame or mid-text-line too long → reset parser to `USB_RX_IDLE`. **Not a timer** — it only runs when bytes arrive, so it never wakes a sleeping node. |
| Buzzer safety | `helpers/ui/buzzer.c` (`BUZZER_TONE_MAX_MS`) | 2 s | Note handler stalls → silence PWM + amp off. The PWM block is autonomous and would otherwise drive the pin forever after a crash or work-queue stall. |

### 15.2 Unnamed, same job

Timeouts and deadlines that are watchdogs in everything but name:

| Mechanism | Location | Bounds |
|-----------|----------|--------|
| RX-latch payload deadline | all three custom radio paths: `lora_radio_zc.c` (`lora_radio_zc_is_receiving()`, `*_max_payload_ms()` from each driver) | A `HEADER_VALID` whose packet never completes would pin the TX gate closed and silently mute the node — continuous RX has no symbol timer. Released at 255-byte airtime +25% +100 ms. See [5.2.1](#521-rx-busy-gate-tx-during-rx-prevention). |
| Stuck-DIO1 counter | `lr11xx_lora.c` and `lr20xx_lora.c` | 5 empty DIO1 cycles → hardware reset. Counting rather than timing; on the LR11xx it complements the wedge watchdog rather than replacing it. |
| CAD timeout | `Dispatcher::checkSend()` | 10 s (or 3 max-length packets) of `isReceiving()` busy with no reception ending → `ERR_EVENT_CAD_TIMEOUT` + `recoverRxState()`, then the transmit is tried through the final gate and the driver's LBT CAD (never over a CAD busy). See [5.2.2](#522-cad-timeout-recovery). |
| Chip-side TX timeout | SX126x `SetTx` deadline (`patch 0003`, "Scale the chip-side Tx timeout from airtime instead of a fixed 10 s"; airtime +25% +500 ms, floored at 10 s, clamped 262143 ms); LR2021 `TIMEOUT` IRQ handler | The chip stops the transmission when this fires, so a fixed value is a truncation, not a safeguard — at SF12/BW62.5 the old flat 10 s cut every packet from 76 bytes up. |
| Serial partial-frame resync | `ZephyrCompanionUSB.cpp` (`USB_FRAME_TIMEOUT_MS`) | 2 s. Parser-level only — deliberately **not** a session or idle timeout; an idle-but-connected companion sits in `RX_IDLE` indefinitely. |
| TCP send timeout | `TcpCompanionTransport.c` (`TX_SEND_TIMEOUT_SEC`, `SO_SNDTIMEO`) | 2 s per send. Native Linux and WiFi companions. A peer that can't accept a frame in the window is wedged → close it, rather than hang the whole queue. Needs `CONFIG_NET_CONTEXT_SNDTIMEO`, which `ZEPHCORE_TRANSPORT_TCP` selects; before 1.18.1 it was off, the option silently failed and sends waited up to 10 s per attempt (`NET_SOCKET_MAX_SEND_WAIT`). |
| Bounded RXTO wait | `patches/zephyr/0010-uarte-pm-suspend-bounded-rxto-wait.patch` | `uarte_pm_suspend()` busy-waits for RXTO with no timeout upstream. Landing in the STOPRX race with bytes in flight spins forever on the main thread and wedges the entire mesh (observed: RAK3401 1W repeater on 1.16.6, CLI answering only `-> busy`). Backstop for the GPS UART PM path in [7.3](#73-gps-adaptersgps). |

### ShadoW overlay on 1.18.1: display timezone migration

`NodePrefs::tz_offset` is the author's float hours in quarter-hour steps. The
UI-only minute cache is derived from it; both UI designs retain ShadoW's GMT
label and companion `tz` command. Companion prefs read the deployed 1.18.0
`zc.tz_min` key once and write only `comp.tz_offset` thereafter. An explicit
zero is preserved. Legacy binary timezone offsets and file sizes stay frozen.
The shared CLI updates the display cache before requesting an E-Paper redraw;
server screens receive the same minute offset. RTC and packet epochs stay UTC.

### DFU screen and satellite luminosity

The update page is offered only on screen-equipped nRF companions with DFU
capability (`DFU MODE`). ESP32 companions have no update screen in either
UI. CLI commands and BLE callbacks are unchanged. The nRF board handoff renders
`DFU MODE`, finalizes the frame and then disables only the backlight. E-Paper
keeps its final frame; USB/app CLI entry uses the same handoff.

An OTA page comes before DFU (the order ends OTA, DFU, Shutdown) on every nRF52 build with a display, companion and server roles alike
(`UI_UPDATE_OTA` in `helpers/ui/ui_task.h`; a `BLE OTA` item in the joystick System → Device menu). A
double press calls `mesh_reboot_to_ota_dfu()`: the companion calls `ZephyrBoard::startOTAUpdate()`, the
server roles post `UI_ACTION_OTA` and run `start ota` on the main thread. The handoff frame reads
`OTA MODE` (`ui_show_dfu_mode(text)`). No USB check: the bootloader's DFU is over BLE.

`ZEPHCORE_GPS_SATELLITE_TELEMETRY` restores the self-channel luminosity field
only on M6 repeater/repeater-bridge. `gps_state_info.satellites` is passed
unchanged, with no GSV/GGA selection or count limit. GPS power, fix acquisition,
duty cycle, settings and callbacks are unchanged. Existing telemetry permissions
still apply; real board-local light takes precedence.

M6 nominal solar power is published on the self channel through the environment
telemetry path: 6 W while the DT charge-detect input is active, 0 W otherwise.
The source is `charge-power-mw` and the GPIO API applies active-low polarity;
failed GPIO reads publish no power field. This is panel rating, not measured
wattage. Boards without both DT properties have no added power field.
