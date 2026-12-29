# CLI Commands

The text CLI of every ZephCore role. Commands are sent over USB serial (CDC-ACM); companions, repeaters and room servers also take them remotely over the mesh from an authorized contact or admin. Commands sent remotely (non-zero `sender_timestamp`) cannot access USB-only commands. A command sent over the mesh to a repeater or room server must be printable text (UTF-8, tabs and line breaks included); one holding other control characters is dropped without a reply.

| Role | Which commands apply |
|------|----------------------|
| **Repeater** | Every section except Room Server, the two Companion sections and Observer |
| **Forwarder** | The repeater's CLI, with per-radio suffixes and `fwd` — see [Forwarder](#forwarder-zephcore-only-config_zephcore_role_forwarder) |
| **Room server** | Shares the repeater's CLI — the common commands (radio, region, password, advert, gps, etc.) plus `setperm` / `get acl` — and adds `room.post` |
| **Companion** | The common commands (`helpers/CommonCLI.cpp`) from USB or the app's CLI, plus Companion BLE, Companion WiFi and Companion Extras. The repeater's and room server's own commands (`setperm`, `get acl`, `discover.neighbors`, `uplink.*`, `room.post`) are not there. Over the mesh, a contact with remote CLI permission gets categorized help and the safe operational subset; secrets, BLE PIN, RF changes, power-off, OTA/DFU and erase stay local |
| **Observer** | Its own small CLI, USB only — see [Observer](#observer-zephcore-only). No other section applies |

**Sources:**
- `helpers/CommonCLI.cpp` — common commands shared by all roles
- `app/RepeaterMesh.cpp` — repeater-specific commands (`setperm`, `get acl`, `region`, `discover.neighbors`)
- `helpers/CommonCLI.cpp` `handleRegionCmd()` — the `region` sub-CLI (as upstream); the `region load` line reader stays in each role
- `app/RepeaterUplink.cpp` — `get`/`set uplink.*` (ESP32 uplink builds only)
- `app/RoomServerMesh.cpp` — room-server-specific commands (`room.post`, `room.posts`)
- `app/ForwarderMesh.cpp`, `helpers/ForwarderPolicy.cpp`, `helpers/ForwarderRules.cpp` — the forwarder's side routing and `fwd`
- `app/PowerPolicy.cpp` — `autoshutdown [on|off]` and `get|set autoshutdown.threshold`, shared by the companion and the server roles; `shutdown.alert [on|off]` on the server roles; `chargewait [on|off]` and `get|set chargewait.threshold` on the repeaters
- `src/main_companion.cpp`, `app/CompanionWifi.cpp` — companion-only commands (`v.*`, `autoshutdown.alert`, `help`, `wifi.*`)
- `app/ObserverMesh.cpp` `handleCLI()`, `app/main_observer.cpp` — the observer's CLI and its `help` banner

> **Commands are case-sensitive**, matching Arduino MeshCore. Remote companion `Help` is normalized to `help`; command names and arguments are not.

> **ZephCore-only commands** are tagged *(ZephCore only)*: Arduino MeshCore has no command of that name
> (checked against its `dev` branch at `3e3150c8`, 2026-10-04). A section whose heading carries the tag is
> ZephCore-only as a whole. Untagged commands exist upstream; where their replies, limits or behaviour
> differ here, the description says so.

> **Request-tag prefix.** If a command is longer than 4 characters and its **third** character is `|`
> (e.g. `a7|reboot`), the first three characters are stripped before dispatch and echoed back at the
> start of the reply. This is how the phone app correlates replies with requests. It means a command
> whose third character is a literal `|` cannot be sent as-is.

> **Help transport.** On a repeater, local USB `help`/`?` prints the complete command catalogue directly
> to the console. Remote admin replies are limited to 161 bytes, or 158 bytes with a request tag, so
> remote `help` returns category names and `help <group>` returns one bounded category. Local-only
> commands (`get prv.key`, `set freq`, `get acl`, `erase`) are not advertised remotely.
> Radio tuning and gain commands are all in `help rf`; there is no separate `help radio` group.
> The `flood.*` limits are in `help flood`, after `help mesh`, and `help ui` follows them; `get role` is in `help sys`; backoff is at the end of `help mesh`. Every setting has its own `get/set` line.
> Neighbour commands are isolated in `help find`.
> Password settings, `setperm`, `alerts join [<token>|y]` and the alerts group key commands (`alerts.group.key`, `alerts.private`) are in `help access`, immediately after `id`.
> Battery commands have their own remote help group (`help bat`); the `bat` command (was `battery`) is its first line.
> Bridge commands and `get` lines are in `help bridge`, `set bridge.key` and the `get/set` settings in `help bridge.cfg`; both exist only in the repeater-bridge role.
> With GNSS, `help gps` lists `gps on|off` together and omits `get gps`; the command still works.
> `help mesh` starts with `advert[.zerohop]` and `meshtimesync [on\|off]`, then the `get/set` lines alphabetically; `help ui` starts with `display.rotate`, `input.rotate` and `leds [on|off]`; it does not list `bl [on|off]`, which still works remotely; `help gps` ends with `help gps.diag` (`gps diag [on|off]`, `get gps diag`); `help find` starts with `discover.neighbors`. `help rf` puts `freqerr` after `freq`, lists one `get/set` per setting and ends with `help rf.adv`, the group with `extra.sf`, `int.thresh`, `radio.rxgain`, `radio.fem.rxgain` and `rxduty` (not in the group list, which has no room for it), and `help cad` puts `txdelay` and `cad.reset` after `cad.stats`, then one `get/set` per setting, `cad.ceiling` among them (the only line on SX127x, where the group has no CAD settings). `get lbt.stats` is in `help stat`; there is no `help lbt`. `help bat` lists `chargewait`, `autoshutdown` and `chargewait.threshold`; `bat.alert`, `bat.stats`, `shutdown.alert` (builds with auto-shutdown), `alerts.group` and the alert interval and threshold are in `help alerts`, listed after `access` (137/157 bytes); `alerts join [<token>|y]`, `alerts.group.key` and `alerts.private` are in `help access` (142/157). The group list ends with `help <grp>` (not `<group>`: the longest list is exactly 158 bytes).
> The `region` group follows `rf`; `help uplink` lists `get/set uplink.enable` before `set uplink.wifi.psk`.
> `help bridge` lists `bridge [on|off]`; its BLE-only commands are hidden while ESP-NOW is selected.
> `help log` lists `log start` and `log stop` only when Zephyr logging is enabled. `log erase` is omitted because repeaters have no log file.
> `stat` and `sys` are the last root groups, with optional `log` between them; `shutdown` is the last command in `help sys`.
> Hardware-specific entries follow devicetree capabilities. DFU, power-source and boot-voltage entries follow the board adapter's Kconfig capabilities; powersaving follows ESP32 light sleep; shutdown requires `CONFIG_POWEROFF`.
> On SX127x, remote help omits CAD and RX duty-cycle entries because that driver has no implementation for them.
> Repeaters run `start ota` and `stop ota` like every other role, on USB and remote CLI (`help sys`).
> `clkreboot` is removed from every role ([ADR 0010](adr/0010-remove-clkreboot.md)); a manual set to an earlier time is slewed back at 1/12 speed ([ADR 0013](adr/0013-backward-clock-corrections-slew.md)).

---

## System

| Command | Description |
|---------|-------------|
| `ver` | Firmware version and build date |
| `board` | Board manufacturer name |
| `power` | Power sources, as upstream: `batt:<mV> mV usb:<yes\|no\|n/a> solar_chg:<yes\|no\|n/a> ext:<yes\|no> charger:<yes\|no>`. `usb` is the nRF52 VBUS detect (`n/a` on other chips); no board reports a solar-charger or charging line yet, so `solar_chg` is `n/a` and `charger` is `no` everywhere. `ext` is the same signal the low-battery shutdown checks |
| `bat` | Battery level: `battery: <V> V (<pct>%)` from the board's battery curve, or `battery: unavailable` without a battery ADC. On a board that detects USB power (nRF52 VBUS, or a `charge-usb-detect` pin) it reads `(<pct>%, charging)` while USB is attached, in every role. Repeaters and room servers extend it with uptime and the low-battery alert settings: `battery: <V> V (<pct>%); uptime: ...; alert: <on\|off>; interval: <h>h; threshold: <mV> mV; stat: <on\|off>`; a repeater with `chargewait` appends `; chargewait: off (<mV> mV)`, `on, <mV> mV` or `on, <mV> mV, waiting until <n>%`, the same text as `chargewait` |
| `get\|set bat.alert.threshold <mV>` / `bat.alert.interval <hours>` / `alerts.group <name>` / `alerts.private 0\|1` / `alerts.group.key <32-hex>`, and the commands `bat.alert [on\|off]`, `bat.stats [on\|off]` (bare, they show the state; no `get`/`set`) and `alerts join [<token>\|y]` | Repeaters and room servers: low-battery alert posted to a group (default `#repeaters`, on, every 12 h, below the default threshold: the battery's empty voltage, the 0% point of the board's discharge curve, plus 10%, so 3410 mV on the generic curve; the threshold takes 2800 to 4200 mV, and a stored `0` (the old "no alerts") loads as `bat.alert off`; interval 1–168 h). It fires on the third low reading in a row (30 s apart), never on external power, and is stored in `/lfs/repeater/battery_prefs`. The companion has its own, `v.batteryalert`. `bat.stats on` (default off) also sends, at a random moment in the first 5 minutes after local 00:00 (`tz.offset`, so nodes do not transmit together), the day's voltage per 4-hour window (first -> last) as one message, `🔋 Заряд:` and lines like `00-04 3.98->3.94V`, to `alerts.group`; it is kept in RAM and cleared after sending. `alerts.group` is public (`#name`, key derived from the name) or private (bare name with its own 16-byte key, stored in `battery_prefs`): `set alerts.private 1` mints a random key, `0` returns to `#name`; `set alerts.group.key` sets one. `get alerts.group` shows `(public)`/`(private)`. Bare `alerts join` prints the group's ZJ1 slip (the `tracking join` format), `alerts join <slip>` previews the name and a key mask, `alerts join y` switches the group at once, no reboot. After any change of the group (these commands, `set alerts.group`, `alerts join y`) the node posts `<name>: alerts join ZJ1…` to the new group, to be copied to the other nodes; it is sent like the daily report (retried every 10 s while no packet is free). Every group command, the key ones included, runs over USB and remote CLI: a remote reply travels inside the admin's encrypted session, as the `alerts join` slip does |
| `reboot` | Reboot immediately |
| `poweroff` / `shutdown` | Power the node off, as upstream: GPS, sensor and buzzer rails off, LoRa held in reset, then System OFF (the power latch released first on soft-power boards). Wake with the user button (nRF) or a power cycle — a node without a reachable button stays off until someone gets to it, so think twice before sending it over remote admin. The shutdown reason `User Request` is recorded for `get pwrmgt.bootreason`. Replies `OK - powering off`; deferred like `reboot` On a board with an e-paper display the screen shows `Battery <V>v` / `Remote Shut Down` and the uptime first, from any CLI (USB, app, remote); it stays visible after the power-off. |
| `leds [on\|off]` | *(ZephCore only, boards with an LED; on the ThinkNode M8 the frontlight flashes on transmit instead)* LED master switch on every role: bare replies `> on` / `> off`, `on`/`off` sets it (see `leds` in the `set` table). `get leds` / `set leds` are not commands: they reply `Error: use leds [on\|off]` |
| `start dfu` | *(ZephCore only)* nRF52: reboot into the UF2 bootloader for drag-and-drop update. ESP32-S3: reboot into the ROM download mode on USB-Serial-JTAG (`303a:1001`), so ordinary `esptool write-flash` and browser flashers can reach the chip. Every other chip replies with an error and does **not** reboot — ESP32-C3/C6 and classic ESP32 never lose the port to USB OTG so esptool resets them itself, and nRF54L15/MG24/STM32WL have no USB device peripheral and are flashed over SWD |
| `start ota` | nRF52: reboot into the Adafruit bootloader's BLE OTA DFU mode, every role, repeaters included (the app's Bluetooth is not needed); the build puts the DFU package next to the UF2 as `<board>-<role>-OTA-<commit>.zip`. The bootloader advertises under its own per-board name (OTAFIX: `T1KE_DFU`, `XIAO_DFU`, `LGTE_DFU` …) and blinks its LED while it waits. A solid LED with no advert while the UF2 drive still works means the SoftDevice is damaged (the `update-…_nosd.uf2` bootloader updates keep it): flash the board's full `…_s140_<ver>.zip` from UF2 mode with `adafruit-nrfutil dfu serial --package <zip> -p <port> -b 115200 --singlebank`, then the app (seen on a T1000-E). ESP32 repeater (S3/C-series): start the WiFi AP + HTTP OTA server, `Started: http://192.168.100.1/update`. ESP32 companion built with `--sysbuild` (releases; not the Heltec V3, Wireless Tracker or the C6 boards): open the BLE OTA window, `BLE OTA open for 600 s`; a passkey-bonded nRF Connect Device Manager uploads `<board>-update.bin` and resets the node; the window stays open while an upload runs. Again while open: `BLE OTA already open (<n> s left)`. Every other build replies `Err: no OTA in this build - flash over USB` and does **not** reboot |
| `stop ota` | *(ZephCore only)* ESP32: stop the WiFi OTA server (`OTA stopped`) or close the BLE OTA window (`BLE OTA closed`); `OTA not active` when nothing is open, `Not supported` elsewhere |
| `powersaving` / `powersaving on` / `powersaving off` | Upstream's command and replies. On ESP32 light-sleep builds (repeaters of boards with `light_sleep: true`, companions of boards with `light_sleep_companion: true`) it gates light sleep: `off` (persisted) keeps the SoC awake, which also keeps a USB Serial/JTAG console attached; `on` allows sleep again, replying `on - After N s (console window)` while the console window is open, else `on - Immediate effect`. Default **on** on those repeaters, and prefs from firmware that stored the field without acting on it are read as on once. Default **off** on companions: a companion sleeps only after `powersaving on`, and then not while a USB host is attached, the display is on, or a Bluetooth link is not yet encrypted. Only built where light sleep is: nRF52/nRF54L (always idle in System ON) and other boards have no `powersaving` command and do not list it in help |

---

## Clock

| Command | Description |
|---------|-------------|
| `clock` | Display current UTC time |
| `clock sync` | Sync clock from the sender's timestamp. A later time is set at once; an earlier one is slewed (the clock runs at 11/12 speed until it matches, so it never goes back; reply `OK - clock slewing back <n> s`), unless it is before the firmware's build day (`ERR: clock cannot go before the build day`). Arms the 7-day mesh-time-sync suppression window. |
| `time <unix_timestamp>` | Set RTC to a specific Unix timestamp. A later time is set at once; an earlier one is slewed as for `clock sync` (reply `OK - clock slewing back <n> s`), unless it is before the firmware's build day (`(ERR: clock cannot go before the build day)`). Arms the 7-day mesh-time-sync suppression window. |

Every clock set (these commands, GPS, the app, mesh time sync, SNTP) is also written to the board's hardware RTC when it has one, so the time survives a power-off.

---

## Advertisement

| Command | Description |
|---------|-------------|
| `advert` | Send a flood-routed self-advertisement (1500 ms delay) |
| `advert.zerohop` | Send a 0-hop (direct only) self-advertisement |

---

## Neighbors

| Command | Description |
|---------|-------------|
| `neighbors` | Display current neighbor list |
| `neighbor.remove <pubkey_hex>` | Remove a neighbor entry by its public key. A prefix is accepted — the hex is truncated to at most 32 bytes and matched at whatever length you give. **Repeater only:** a room server keeps no neighbour table, lists neither command in its help, and `neighbors` answers `not available` there. |
| `discover.neighbors` | *(repeater only)* Broadcast a node discovery request to find nearby nodes; responses are collected for 60 s (as upstream `bf9c6cb5`). Takes no arguments — anything after it replies `Err - discover.neighbors has no options`. A repeater with `repeat off`, or with both advert intervals at `0` (a hidden node, as upstream `f19733e4`), does not answer. Not implemented on room servers. |

---

## Security & Access Control

| Command | Description |
|---------|-------------|
| `password <new_password>` | Set the admin password (**max 15 characters**). An empty one is refused: a stored empty admin password matches no login, so admin is then only reachable through the ACL (`setperm`) or the serial console |
| `setperm <perms_hex> <pubkey_hex>` | *(ZephCore only)* Set ACL permissions for a node (app format: 2-char hex perms first). A small-order key (the all-zero key among them) is refused with `Err - invalid params` |
| `setperm <pubkey_hex> <perms_dec>` | Set ACL permissions for a node (Arduino format: pubkey first, decimal perms) |
| `get acl` | *(USB only)* List all ACL entries, as upstream: `ACL:` then one `<perms hex> <public key hex>` line per entry, printed straight to the console (the `  -> ` reply line is empty). Guest entries (permissions 0) are skipped. |

> **Password length:** admin and guest passwords are capped at **15 characters** (16-byte storage incl. NUL; same limit as Arduino MeshCore). The login-send path silently truncates anything longer, so a password >15 chars will never authenticate. Applies to `set guest.password` as well.

> **`allow.read.only` is room-server only.** `RoomServerMesh.cpp` is its sole consumer; `RepeaterMesh.cpp` never reads it, so on a repeater the setting silently did nothing. The CLI now only exposes it on `CONFIG_ZEPHCORE_ROLE_ROOM_SERVER` builds — a deliberate divergence from Arduino MeshCore, whose shared CommonCLI offers the knob on every role. The pref itself is unchanged: it stays byte 114 of the on-flash prefs layout, identical to Arduino's, so existing prefs files are unaffected.

> **Guest access differs by role, matching Arduino MeshCore.** On a **repeater**, an empty `guest.password` (the default) means *open* guest access — a blank submitted password logs in as `PERM_ACL_GUEST`, which cannot run CLI commands or read the access list, so it gets login plus status/telemetry only. On a **room server**, an empty `guest.password` *disables* guest login, so a room is never accidentally left open; to run an open room use `set allow.read.only on`, which grants read-only (`PERM_ACL_GUEST`), not post rights. Set a non-empty `guest.password` to require one on either role. On both roles a login only ever raises a client's role, never lowers it; lowering is `setperm`'s.

---

## Room Server

| Command | Description |
|---------|-------------|
| `room.post <message>` | Post a message to the shared room as the server itself (system post). Pushed to clients like any other post. |
| `get\|set room.posts <n>` | *(ZephCore only)* How many of the newest posts the room keeps in RAM, 1 to the build's capacity `CONFIG_ZEPHCORE_MAX_UNSYNCED_POSTS` (capacity **128**, default **32** as upstream). The RAM for the capacity (about 188 bytes a post) is reserved whatever the setting. Lowering it drops the oldest posts at once; no reboot. `get` replies `room.posts: 32 (max 128)`. Kept in `prefs.json` (`zc.room_posts`, 0 = the default). USB and remote CLI. Posts are still lost on reboot. |
| `set repeat on` | Replies `ERR - repeat now deprecated`, as upstream (1.18.0): a room server never forwards other nodes' packets. `set repeat off` and `get repeat` are the common commands |

---

## Region Filtering

Regions control which flood packets the repeater forwards. The region tree is hierarchical; the wildcard `*` region is the root.

| Command | Description |
|---------|-------------|
| `region` | Export the current region map (indented text tree) |
| `region load` | Enter interactive region load mode. Paste indented region lines; send a blank line to commit. Any unindented command (e.g. `reboot`) aborts the load without committing, and then runs |
| `region save` | Save the current region map to persistent storage |
| `region def <token> [...]` | Cursor-walk bulk region builder — define a hierarchy in one line (see below) |
| `region put <name> [<parent>]` | Create a region; default parent is the wildcard root. Flood is **allowed** by default (use `region denyf` to deny) |
| `region remove <name>` | Remove a region (must have no children) |
| `region get <name>` | Show a region's parent and flood-allow flag |
| `region home [<name>]` | Get (no arg) or set the home region |
| `region default [<name>\|<null>]` | Get (no arg), set, or clear (`<null>`) the default flood scope. Originated floods (self-adverts, etc.) are scoped with this region's TransportKey. Auto-creates the region if it doesn't exist and persists immediately |
| `region allowf <name>` | Allow flood packets in a region (clears deny-flood flag) |
| `region denyf <name>` | Deny flood packets in a region (sets deny-flood flag) |
| `region list allowed` | List all regions that allow floods |
| `region list denied` | List all regions that deny floods |

**Un-scoped floods:** plain floods, and transport floods whose first code is `0` (no region computes `0`; as upstream 1.18.0). The wildcard `*` decides them: `region denyf *` stops forwarding them, and `flood.max.unscoped` limits their hops. Upstream applies neither to the code-`0` case; ZephCore applies both. A reply to such a request is sent un-scoped.

**Region load format:** one region per line, indented with spaces to indicate depth. Append `F` after the name to mark flood-allowed (otherwise flood is denied by default).

**`region def` format:** space-separated tokens; a cursor starts at `*`. Each token is `name` (create child of cursor, advance cursor to it) or `name|jump` / `name,jump` (create child of cursor, then move cursor to the existing region `jump`). Does **not** auto-save — follow with `region save`. Reply is the updated region tree. Example — branched tree: `region def west pnw or pdx|pnw wa sw-wa`. Example — flat list: `region def west|* pnw|* or|* pdx|*`.

---

## Statistics & Logging

| Command | Description |
|---------|-------------|
| `clear stats` | Reset all statistics counters. Local-only on companion |
| `send.heard <ts>` | *(ZephCore only, companion)* One-shot heard-count for a channel send with that message timestamp: `> <n>` is how many neighbours repeated the flood, `0` — nobody did yet, `-1` — unknown timestamp or the measurement already expired. Query a few seconds after the send (5 is a good window); the stored send and its count are consumed. Also `get send.heard <ts>`. Local-only |
| `stats-core` | *(USB only)* Display core mesh statistics |
| `stats-charge` | *(repeaters and room servers)* The battery voltage collected today by `bat.stats on`: one line per 4-hour window with readings, `[00-04] 3.98V -> 3.94V` (first -> last), without the group message's name and header (the message itself uses the shorter `00-04 3.98->3.94V`). `stats-charge: off (bat.stats on)` while it is off, `stats-charge: no data yet` before the first reading. Not cleared by `clear stats` |
| `stats-radio` | *(USB only)* Display radio statistics |
| `stats-packets` | *(USB only)* Display packet statistics |
| `log start` | Enable additional RX/TX lines in Zephyr logging when `CONFIG_LOG=y` |
| `log stop` | Disable those additional RX/TX lines |
| `log erase` | Repeater and room-server have no log file; this legacy command has no effect and is omitted from their help |
| `log` | *(USB only)* Repeater and room-server have no log file; this legacy dump has no effect and is omitted from their help |
| `erase` | *(USB only)* Factory reset: erase the entire LittleFS volume, the BLE-bond NVS, and external QSPI flash, then reboot |

> **`erase` is a true factory reset.** It flattens `lfs_partition` (identity, prefs, ACL,
> region map, logs), `storage_partition` (BLE bonds) and `qspi_storage_partition` where
> present — not just the files under `/lfs/repeater/`. The node comes back with a new
> identity and default prefs. Erasing the volume rather than unlinking files is what makes
> it able to recover a volume another firmware has written into: on nRF52840 the Adafruit
> core's filesystem (used by Arduino MeshCore and Meshtastic) sits at 0xED000, inside our
> `lfs_partition`, and its format scribbles the top 7 blocks of our volume. Switching
> between Arduino-core firmware and ZephCore on nRF52840 needs an erase in **both**
> directions — `tools/formatter` or a full chip erase.

---

## GPS

| Command | Description |
|---------|-------------|
| `gps` | GPS status, upstream's form (1.18 GPS rework, `6c9600e1`): `> on, <activity>, <last fix>, <mode>` or `> off, <mode>`. Activity: `active` (acquiring), `waiting` (asleep between duty-cycle fixes), `inactive`. Last fix: `N sats <age> ago` or `no fix` (age in `s`, `m` or `h`, rounded down). Mode: `continuous` or `periodic (Ns)` (`gps period`). `Error, gps provider not found` when there is no GPS, which also covers a boot probe that heard no NMEA within 10 s of the first power-on (no module fitted), until the next boot. Upstream's `off(hw)` (a hardware GPS switch) does not occur here |
| `get gps` | *(ZephCore only)* The detail: `> on state=<off\|standby\|acquiring> sats=N fix=Ns ago lat= lon=`, or `no fix next=Ns` (seconds to the next wake); `> off`; `> not found` where `gps` says `Error, gps provider not found` |
| `gps diag` | Receiver liveness, in upstream's key form: `> req:<0\|1> en:<0\|1> ok:<n> sat:<n> fix:<0\|1> fa:<ms\|never> bc:<n> sc:<n>`. `req` is the requested setting, `en` the module powered and searching (0 in duty-cycle standby), `ok` NMEA sentences the driver has parsed since boot (a count that stops rising means the module or its UART went silent, whatever `sat` says), `fa` the age of the last validated fix, `bc`/`sc` module power-on/off counts. Upstream's UART byte and bad-checksum counters are absent: the GNSS driver only passes valid sentences. Module configuration results are `get gps diag`, armed by `gps diag on` |
| `gps sync` | Take a fresh fix now (wake the GPS or extend its window); the fix sets the clock. `OK`; `Error, gps is off` (upstream instead waits for the next fix) / `Error, gps provider not found` |
| `gps fix` | The last fix, upstream's form: `> Fix (N sat): <lat>, <lon>` while the fix is live (acquiring, a fix in the last 2 s), `> Fix <age> ago (N sat)[, acq <t>]: <lat>, <lon>` otherwise, `> No fix[, acq <t>]` before any fix since boot. `acq` is how long the current acquire window has run, shown while acquiring |
| `gps once` / `gps once -s` | A fix now. GPS off: powered on for one acquire window (the long cold-start one) and off again after a validated fix or the timeout, `OK - turning on and acquiring`; nothing is saved, and `gps on` during the window keeps it on. In duty-cycle standby: woken now, `OK - waking gps`. Already acquiring: the window is extended as `gps sync`, `OK - gps already on`. `-s` is accepted and changes nothing: every validated fix sets the clock here. `Error, gps provider not found` without a GPS |
| `gps period` / `gps period <value>` | The acquisition period, upstream's name for `set gps duty`: the same setting. `> 0 (continuous)` or `> N` (seconds). A value is digits with an optional `s`, `m`, `h` or `d` (`30m`, `48h`, `2d`); `0` = continuous. Setting it also turns the GPS on (saved), as upstream; clamped like `set gps duty` (10 s to 1 week), so `gps period 5` stores 10. `Error, invalid gps period` / `Error, gps provider not found`. Stored in prefs.json as `gps.int`; upstream's new `gps.period` key is not written, so the prefs.json format is unchanged |
| `gps firstfix` / `gps firstfix <value>` | Limit of a first-fix acquire window, upstream's command (#3823): `> N` (seconds) or `> 0 (no limit)`. A value takes `gps period`'s syntax (`30m`, `1h`); `0` = search until a fix; at most `1d`. `OK`, `Error, invalid first fix timeout`, `Error, gps provider not found`. Saved (`gps.ffix`); unset, the build default (`CONFIG_ZEPHCORE_GPS_FIRST_FIX_TIMEOUT_SEC`, 300 s) applies, where upstream's default is 1 h. A first-fix window under way takes the new value at once, counted from its start. **Where upstream differs:** upstream applies it to periodic windows until the first fix since boot; here it is the window after enable and, on a companion, every window after a full power-off (`set gps standby`), the first window of a repeater included. A `gps once` window stays bounded with `0` (by the build default) |
| `gps fix_stats` | Time to first fix, upstream's form: `> ttf:<last>/<max> ok:<n> miss:<n>`. `ttf` is the time from the start of an acquire window to its first good fix (4+ satellites, rounded to the second, one unit), `-` before any; `ok` / `miss` the current run of windows that got a fix / ended without one. A window that `gps off` cuts short counts as neither. RAM only, since boot. Not listed in `help` |
| `gps guard` | *(builds with `CONFIG_ZEPHCORE_GPS_GUARD`, as upstream's `GPS_GUARD`)* Anti-spoofing guard status: `> <fix> time <time>`. Fix: `ok Nsat` (trusted), `settle n/5` (consistent fixes so far), `rej <sats\|hdop\|region\|fence\|jump>[ <d>km]`, `no fix Nsat`. Time: `ok +Ns` (last GPS time taken, offset to the clock), `wait` (taken before, no current trusted fix to check again, e.g. asleep between fixes), `rej <nofix\|range\|step>[ Ns]`, `-` (none yet). `... ALERT gps-clk +Ns Mm` while a trusted fix has disagreed with the clock by the same offset for an hour or more; `> off` when off. `Error, gps guard not supported` without a GPS |
| `gps guard on` / `gps guard off` | Turn the guard on or off; saved (`gps.guard`, default on). Off: every fix and GPS time is taken, as a build without it. `OK` |
| `gps guard accept` | While a time alert is up: take the GPS time and set the clock. `OK - clock set from GPS`; `Error, no time alert`; `Error, no current trusted fix with the alerted time` |
| `gps fence` / `gps fence <metres>` | Radius around the reference position (`gps ref`) outside which fixes are rejected; `0` = off, at most 20000000. Default `CONFIG_ZEPHCORE_GPS_GUARD_FENCE_M` (1000); a value set here is saved (`gps.fence`). `> N`; `OK` / `Error, invalid fence` |
| `gps ref` | The fence's reference position, `> <lat>, <lon>`: the configured `lat`/`lon` on a repeater or room server, following `set lat`, `set lon` and `gps setloc`. A companion has none (`0.000000, 0.000000`, fence off): its lat/lon follows the GPS, as upstream |
| `gps on` | Enable GPS module. `OK` / `Error, gps toggle not found` |
| `gps off` | Disable GPS module, `OK`. Persisted: a repeater or room server with GPS off stays off across reboots. A full power-off on every board (nothing is kept powered for a fast restart, so the fix after `gps on` is a cold start with the long acquire window). Boards whose GPS has no power line (RAK4631, RAK3401 1W, Station G2) put the module to sleep over UART |
| `gps setloc` | Update stored latitude/longitude from the last GPS fix (unchanged if there has been none since boot). `OK` |
| `gps advert` | Show current location advertising policy: `> none`, `> share` or `> prefs` |
| `gps advert none` | Do not include location in advertisements. `OK`; `Error, invalid policy` for anything else |
| `gps advert share` | Include live GPS location in advertisements |
| `gps advert prefs` | Include stored lat/lon from prefs in advertisements. `get advert.loc` / `set advert.loc` are the same setting under upstream's newer name |
| `set gps duty <sec>` | *(ZephCore only)* The setting upstream calls `gps period` (seconds only, does not turn the GPS on). GPS duty interval (standby seconds between fixes). `0` = always-on (continuous; streams fresh fixes, can download a full almanac). Floor 10s, cap 604800 (1 week). Persists to flash, applied live. |
| `set gps duty default` | *(ZephCore only)* Reset GPS duty to the role default (repeater/room 48h, companion 300s) |
| `set gps standby <sec>` | *(ZephCore only)* Every board. Duty intervals up to `<sec>` keep the GPS module's state between fixes (a fix in seconds on wake); longer intervals power it off fully (cold start, minutes, but no draw in between) and give each wake the long acquire window (`gps firstfix`, 300 s by default, on a companion instead of 120 s; servers always use 300 s after their first window). `0` = always power off fully. Default 3600. Cap 604800. Persists to flash; applies at the next standby. What "keeps its state" means depends on the board: backup sleep with the RTC supply kept (T1000-E; MeshTracker X1 and ThinkNode M8, which use it on both sides of the limit and for `gps off`), the module's standby pin with the supply kept (SenseCAP Solar). A board with a single way to switch its GPS off (a bare supply switch, a bare standby pin such as the Wio Tracker L1, or the UART sleep command) does the same on both sides of the limit. |
| `set gps standby default` | *(ZephCore only)* Reset the standby threshold to 3600 s |
| `gps diag on\|off` | *(ZephCore only)* Arm GPS module-configuration diagnostics (see below). Not persisted — clears on reboot. Bare `gps diag` stays upstream's liveness report above; `set gps diag` replies `Error: use gps diag [on\|off]` |

**GPS configuration diagnostics.** At boot the firmware configures the GNSS module — constellations, AssistNow/EASY, minimum elevation, fix rate — and on modules driven over raw NMEA those commands are sent **blind**: nothing reads the module's reply, so a silently rejected configuration is indistinguishable from a working one. These two commands make that visible.

```
gps diag on           # arm it
gps off               # power-cycle the module...
gps on                # ...which re-runs configuration and records the result
get gps diag          # read it back
```

Sample reply:

```
> diag=on cfg=uart age=910s rx=120 mod=URANUS5 sent=12/336B sys=G3/R4/E0/B3/?0
```

- `rx=` NMEA sentences the driver has parsed. **Check this first** — it is the only field that cannot be misread. Non-zero means the module is alive, at the right baud, and talking, so anything still wrong is signal or antenna. Zero means nothing is arriving at all, and no antenna work will help
- `cfg=` which path ran — `uart` (raw PMTK+PCAS+UBX, or PAIR on the T1000-E), `api` (driver GNSS API), `blind` (nothing sent: MeshTracker X1, ThinkNode M8, or neither path available), or `never-run`
- `mod=` module identification, from a CASIC `$GPTXT` version reply or a u-blox `$PUBX` poll response, or `no-reply`. Only an explicit software-version token is accepted as an identity — TXT sentences also carry warnings, and a warning reported as an identity is worse than no answer
- `sent=` commands/bytes written to the module (UART path), or `sys_ret=`/`rate_ret=` return codes (API path)
- `sys=` tracked satellites per constellation from GSV talker IDs: **G**PS / GLONASS (**R**) / Galileo (**E**) / **B**eiDou / other. A constellation that stops reporting for 30 s decays to zero rather than showing a stale count

`sys=` totalling more than `sats=` in `get gps` is expected, not a discrepancy: GSV counts satellites **tracked**, GGA counts satellites **used in the fix solution**.

**`rx=` first, then `mod=`.** `rx=` is the only field that cannot be misread: non-zero means the module is alive, at the right baud and talking, so anything still wrong is signal or antenna; zero means nothing is arriving at all. `mod=` then tells you whether the module *heard* us — everything on this transport is written blind, so a module that hears nothing looks exactly like one that hears everything and ignores it. `mod=no-reply` with `rx=` climbing means the receive direction works but our transmit does not reach it: wiring or pin assignment, not configuration.

**`sent=` proves transmission, not acceptance.** Only `sys=` shows what the module actually did. A module still running its factory or previously saved configuration reports `G` non-zero with the rest at `0`. Note `B0` is expected on u-blox M8 (BeiDou is deliberately disabled — only three major constellations can run concurrently), and `?0` is normal outside Japan (QZSS is regional).

The generic-NMEA path sends three protocols — PMTK (MediaTek), PCAS (CASIC: Quectel L76K/L76KB, Air530Z) and UBX (u-blox) — because a WisBlock-style GPS slot can hold any of them and each family ignores what it does not understand. Related build option: `CONFIG_ZEPHCORE_GPS_NAV_MODE` sets the CASIC navigation dynamic model (`$PCAS11`), defaulting to stationary for repeaters and room servers and automotive otherwise. It is worth setting because that model is stored *in the module* and survives reflashing the host — a slot module that previously lived in another device can arrive stuck in an airborne model that quietly degrades fixes on a fixed site. CASIC modules do not save the other settings, so about a second after every GPS power-on (`gps on` and each duty-cycle wake) the sentence selection, navigation model and constellation set (`$PCAS03`, `$PCAS11`, `$PCAS04`; on generic-NMEA boards also MediaTek's constellations, EASY and AIC) are written again; a board whose standby cuts the supply would otherwise fall back to GPS + BeiDou after its first sleep. Every GNSS board does this by default (`CONFIG_ZEPHCORE_GPS_REAPPLY`); other receivers ignore the sentences.

Caveats: the `sys=` tally needs `CONFIG_ZEPHCORE_GPS_SAT_DIAG` (default on for repeaters, off for companions to save RAM) — the reply says so when built without it. Only the raw-UART path is re-run on `gps on`; boards with a real GNSS driver (Air530Z, LC76G) keep reporting their boot-time result, because that path goes through `modem_chat_run_script()`, which is safe only at boot. On those boards `E0` is also expected — the Air530Z driver supports GPS/GLONASS/BeiDou but not Galileo, and the firmware falls back automatically.

---

## Sensor Settings

| Command | Description |
|---------|-------------|
| `sensor list [<start_idx>]` | List custom sensor settings, one `name=value` per line; when the reply is full it ends with `... next:<idx>` (pass that index to continue) |
| `sensor get <key>` | Get a custom sensor setting value by key |
| `sensor set <key> <value>` | Set a custom sensor setting value |

As upstream, the one setting is `gps` (`0`/`1`), listed only on a board with a GPS; `sensor set gps_interval <sec>` also works and sets the duty interval. Neither is saved — `gps on|off` and `set gps duty` are.

---

## Radio (Temporary Override)

| Command | Description |
|---------|-------------|
| `tempradio <freq>,<bw>,<sf>,<cr>,<timeout_mins>` | Apply temporary radio parameters; automatically reverts after `timeout_mins` (1–35000, about 24 days; longer is refused). Constraints: freq 150–2500 MHz, bw a LoRa bandwidth: 7.8, 10.4, 15.6, 20.8, 31.25, 41.7, 62.5, 125, 250 or 500 kHz (LR1110 boards start at 10.4, LR2021 boards at 31.25 and also take 203, 406, 812 and 1000, SX127x boards start at 62.5). Any other value is refused, sf 5–12, cr 5–8. Saved prefs are never mutated — concurrent `set` commands and reboots both restore the real saved values. That now covers adaptive CAD too: the visited preset runs at its own base detPeak (the learned offset addresses a different ladder there), the staircase is suspended for the duration so no visitor value can reach prefs, and the revert restores the learned offset. `get cad` shows `a:tmp` while the window is open. The anti-mute TX-starvation safety still runs, on the visitor's offset. |

---

## Forwarder (ZephCore only; `CONFIG_ZEPHCORE_ROLE_FORWARDER`)

The forwarder is one node on two radios: side `a` is the `lora0` radio, side `b` the `lora1` radio (fixed to the
hardware; renaming a side does not change it). It takes the repeater's whole CLI. Each radio has its own copy of the
keys below; everything else is the node's and is the same on both sides (ADR 0015). How it works, setup and
rule examples: [FORWARDER.md](FORWARDER.md).

**Per-radio keys** (`get`/`set`): `name`, `radio`, `freq`, `tx`, `af`, `dutycycle`, `rxdelay`, `txdelay`,
`direct.txdelay`, `int.thresh`, `agc.reset.interval`, `cad.auto`, `cad.busycap`, `cad.ceiling`, `cad.offset`,
`cad.reset`, `cad.stats`, `probe.interval`, `lbt.cadsym`, `lbt.stats`, `freqerr`, `dc.restarts`, `extra.sf`, `radio.rxgain`,
`radio.fem.rxgain`, `rxduty`, `advert.interval`, `flood.advert.interval`, `path.hash.mode`.
**Per-radio commands**: `tempradio`, `advert`, `advert.zerohop`, `stats-radio`, `stats-packets`,
`discover.neighbors`.

| Where the line comes from | Per-radio key without suffix | `.peer` suffix | `.a` / `.b` suffix |
|---|---|---|---|
| Remote admin over LoRa | the side you are logged in through | the other side | that side |
| USB serial | refused: `Err - <key> is per radio, use <key>.a or <key>.b` | refused | that side |

The suffix goes on the key or command word: `set freq.b 869.432`, `get name.peer`, `set radio.a 869.618,62.5,8,5`,
`tempradio.b 869.4,62.5,7,5,10`, `advert.zerohop.b`, `stats-radio.a`. A shared key with a suffix is refused
(`Err - <key> is shared by both radios, no suffix`). Over serial, `advert` and `advert.zerohop` without a suffix
send from both radios, and `clear stats` always clears both; the reply then has an `a:` and a `b:` line.
`neighbors` lists both radios' neighbours, each line ending in `:a` or `:b`. `get role` answers `forwarder`.

### `fwd` — what crosses between the radios

Rules are checked after the repeater's own forwarding checks (hop limits, regions, `loop.detect`, `filter`), only
for packets that would cross. First match wins; with no match the default applies. A new forwarder has no rules and
`default deny`: nothing crosses until rules are added. Rules persist in `/lfs/repeater/fwd`.

| Command | Description |
|---------|-------------|
| `fwd` / `fwd list [n]` | The rules, numbered, from rule `n` on (for replies too long for one radio packet), and the default |
| `fwd add <dir> <allow\|deny> [field ...]` | Append a rule. `<dir>` is `a>b`, `b>a` or `both` |
| `fwd ins <n> <dir> <allow\|deny> [field ...]` | Insert a rule at position `n` |
| `fwd del <n>` | Delete rule `n` |
| `fwd default allow\|deny` | What a packet no rule matches gets |
| `fwd clear` | Delete every rule; the default stays |
| `fwd stats [n]` | Packets carried each way (`a>b:`, `b>a:`, counted when queued on the far radio), then how often each rule and the default decided, since boot |
| `fwd help` | Syntax summary |

Fields (all given must match):

| Field | Matches |
|---|---|
| `route=` | `flood` (both kinds), `uflood` (un-scoped), `tflood` (region-scoped transport flood), `direct`; a comma list |
| `type=` | payload type: `req`, `resp`, `txt`, `ack`, `advert`, `grp_txt`, `grp_data`, `anon_req`, `path`, `trace`, `multipart`, `control`, `raw`; a comma list |
| `region=` | the packet's transport code is the region's. `#name`, or a bare name, is the public hashtag region; `$name` is a private region from the region map |
| `channel=` | a `grp_txt`/`grp_data` packet that verifies with the channel: `#name` (hashtag channel) or the 32-hex-char key. The hash byte and the MAC must both match |
| `hops<=` | the hop count as received, 0–63 |

A direct packet only reaches the rules when the forwarder is its next hop, and not when the hop after the forwarder is
a neighbour heard only on the radio it arrived on, so `fwd add both allow route=direct` carries replies and paths without
carrying another node's direct traffic. A region-scoped flood reaches the rules only if its region is in the region
map with floods allowed (`region put`), as on a repeater. The filter of a meshcore-forwarder that carries all direct
traffic and floods of region `#cs` or channels `#cs`/`#hamradio`:

```
region put #cs
region save
fwd add both allow route=direct
fwd add both allow region=#cs
fwd add both allow type=grp_txt channel=#cs
fwd add both allow type=grp_txt channel=#hamradio
```

---

## Repeater Uplink (ZephCore only; ESP32 + `CONFIG_ZEPHCORE_REPEATER_UPLINK`)

These commands configure observer-style WiFi+MQTT packet reporting from repeater role.
All `set uplink.*` changes are saved immediately and only applied after reboot.

| Command | Description |
|---------|-------------|
| `get uplink.status` | Uplink runtime state: enabled flag, WiFi state, MQTT state, reboot-required flag |
| `get uplink.enable` | Uplink enable flag (`on`/`off`) |
| `get uplink.wifi.ssid` | Configured WiFi SSID |
| `get uplink.mqtt.host` | Configured MQTT broker host |
| `get uplink.mqtt.port` | Configured MQTT broker port |
| `get uplink.mqtt.tls` | MQTT TLS mode (`0`/`1`) |
| `get uplink.mqtt.user` | Configured MQTT username |
| `get uplink.mqtt.iata` | Configured IATA/site code used in MQTT topic |
| `set uplink.enable <on\|off>` | Enable or disable repeater uplink *(reboot required)* |
| `set uplink.wifi.ssid <ssid>` | Set WiFi SSID *(reboot required)* |
| `set uplink.wifi.psk <psk>` | Set WiFi password *(reboot required)* |
| `set uplink.mqtt.host <host>` | Set MQTT host *(reboot required)* |
| `set uplink.mqtt.port <port>` | Set MQTT port 1–65535 *(reboot required)* |
| `set uplink.mqtt.tls <0\|1>` | Set MQTT TLS mode *(reboot required)* |
| `set uplink.mqtt.user <user>` | Set MQTT username *(reboot required)* |
| `set uplink.mqtt.password <pass>` | Set MQTT password *(reboot required)* |
| `set uplink.mqtt.iata <code>` | Set MQTT site code *(reboot required)* |

---

## Companion BLE

Companion builds. Upstream's commands and replies (#3754); reachable over USB, from the app's CLI and, as upstream, over the air from a contact with remote CLI permission.

| Command | Description |
|---------|-------------|
| `get ble.name` | The Bluetooth name: `> <name>`, the saved one or the default `MeshCore-<node name>` |
| `set ble.name <name>` | Advertise `<name>` instead of the default, without the `MeshCore-` prefix (so apps that filter on it no longer list the node). Saved (`comp.ble_name`, up to 31 characters); `> BLE name is now <name> (reboot to apply)`. `Error, bad chars` for `[ ] \ : , ? *`, as `set name`. The advertised name is cut to 28 characters and to printable ASCII (`;` becomes `-`), as the default; a name with nothing left after that falls back to the default |
| `set ble.name` | Back to the default: `> BLE name reset to MeshCore-<node name> (reboot to apply)` |

Applies at the next boot, as upstream. Renaming the node (`set name`, the app) changes the default name at once; a saved `ble.name` stays.

---

## Companion WiFi (`CONFIG_ZEPHCORE_COMPANION_WIFI`)

Companion builds of boards whose `zephcore.yml` declares `capabilities: wifi: true` (the PSRAM ESP32-S3 boards, plus Heltec V3, Wireless Tracker and the two C6 boards with fewer contacts) join a WiFi network and serve the companion protocol over TCP on port 5000, beside BLE and USB. Upstream's commands and replies; every change applies on the next reboot. Remote CLI exposes only status, IP and enabled state; SSID and password access stays local.

| Command | Description |
|---------|-------------|
| `set wifi.ssid <name>` | Network to join (up to 32 characters; spaces allowed) |
| `set wifi.pwd <password>` | Its password (up to 63 characters; empty = open network) |
| `get wifi.ssid` / `get wifi.pwd` | The saved values (`(not set)` for no SSID) |
| `set wifi.enabled <0\|1>` / `get wifi.enabled` | Join the saved network at boot (default 1; nothing happens until an SSID is set) |
| `set wifi.clear` | Forget SSID and password |
| `get wifi.status` | `connected` once the link is up and DHCP has an address, else `disconnected` |
| `get wifi.ip` | The address the app connects to (`(not connected)` otherwise) |

---

## Companion Extras (ZephCore only)

Companion builds only. They run from USB, the app's CLI and, where listed by categorized `help`, from a contact with remote CLI permission. Every `set` here is persisted. Remote replies are limited to one CLI packet. Identity/WiFi secrets, BLE PIN, RF changes, ADC calibration, autoshutdown changes, `poweroff`, OTA/DFU and erase remain local; `shutdown` runs remotely (listed last in the remote `help sys`). Also local-only: `set tracking.interval`, `get/set v.batteryalert`, `get/set v.contact`, `display.rotate [on|off]`, `input.rotate [on|off]`, `set wifi.enabled`, `autoshutdown.alert on|off`, `clock sync`, `time <epoch>`, `get/set tz.offset` and `get bootloader.ver`. `bat` and `geo save` run remotely. The M3-MAMA profile (`CONFIG_ZEPHCORE_REMOTE_FULL_CLI`) takes every command remotely except `start dfu`, `erase`, `get/set prv.key`, `set ble.name`, `set freq`, `set radio`, `tempradio`, `offgrid on|off` and `set repeat` (the same off-grid switch); after `start ota` the nRF52 bootloader waits for an upload with no timeout, off the mesh until it is updated or reset. The remote help is split into one command per line (groups `rf`, `rf.adv`, `advert`, `flood`); `meshtimesync` is listed under `sys` and `dc.restarts` under `stat`.

Remote `sos` and `tracking on|off` execute silently. This includes SOS waiting/final
transmissions and every tracking report. USB, app CLI and UI launches keep their
normal notification sounds.

On T1000-E and ThinkNode M3, one short button press while a manual SOS is
waiting for GPS cancels it, restores the previous GPS enabled/duty state and
plays the forced Fall-cancellation tone, then sends `❌ SOS отменён` to
`#sos`. The press does not also start the normal advert/SOS gesture window.
Fall acknowledgement is unchanged.

| Command | Description |
|---------|-------------|
| `help` / `?` | Lists command groups; `help <group>` returns one packet-sized group |
| `get v.contact` | Whether the virtual contact that delivers device notices to the app is shown: `v.contact: on` or `off` |
| `set v.contact <on\|off\|1\|0>` | Default **on**. `off` removes the contact from the app and is the only durable way to disable its notices |
| `get v.batteryalert` | Low-battery alert threshold: `v.batteryalert: <mV> mV`, `default (<mV> mV)` or `off` |
| `set v.batteryalert <mv\|0\|default>` | `0` = off, else 1–5000 mV. `default` is the auto-shutdown threshold + 200 mV, or 3500 mV on a build without auto-shutdown. The alert is a v-contact notice, so it needs `v.contact on`; it fires on the third low reading in a row (30 s apart), never on external power, and once per discharge — it re-arms on external power, on recovery to 150 mV above the threshold, or when the threshold is changed |
| `reply get <n>` | *(ZephCore only, display builds)* Shows quick-reply preset `n` (1..7) for the message feed as `> <text>`; an empty slot answers `> `. Local-only |
| `reply set <n> <text>` | *(ZephCore only, display builds)* Stores quick-reply preset `n` (1..7) for the message feed. The text is the rest of the line, up to 30 characters including spaces; empty text clears the slot. Answers `OK - reply 3: Иду` or `OK - reply 3: cleared`. The slots persist as `qr0..qr6` in prefs.json. Local-only |
| `nav [start\|stop]` | *(ZephCore only, boards with GNSS)* Without arguments reports navigation with the selected point: `nav: off  1-GPS HOME`, or `nav: on  1-GPS HOME  2.34 km  NE` with the distance and direction to it (a fresh fix, else `nav: on  1-GPS HOME  ?? km  ?`). `start` answers `OK - Navigation to 1-GPS HOME  43.24112,76.92730` (point and coordinates), is local-only and is refused while a point save is running (`ERROR: saving home point`) or on an unsaved point (`ERROR: point not saved`); the route target is pinned at start — re-selecting points (`wp <n>`, double-tap cycle) does not redirect it. `stop` (and arrival) powers the GPS down and returns `gps duty` from memory unless tracking, geo or sos still use it (with only geo left, its 120 s duty returns). The bare status is also reachable from remote CLI |
| `wp [list\|n\|clear]` | *(ZephCore only, boards with GNSS)* Waypoint list and selection (`*` marks the selected one; the selection replies with the point coordinates, `OK - wp 2 FREE  43.24112,76.92730`); `clear` resets 2–10 to `FREE`, point 1 is always `GPS HOME`, and is refused while navigating (the route's target lives in those slots). Only `wp list` is reachable from remote CLI |
| `wp save [n [name]]` | *(ZephCore only, boards with GNSS)* Saves the current GPS fix into the selected slot or slot `n` and selects it; the coordinates land on a fresh fix like the screen (5 min timeout). An optional `name` (max 10 chars including spaces) renames the slot immediately; without it a `FREE` slot becomes `SAVED` on save and other names stay — a re-save of coordinates never overwrites a set name. The target slot is pinned when the save is requested: re-selecting points while the fix is pending does not redirect the save. `wp save 1 ...` with a name is refused. Local-only except under `ZEPHCORE_REMOTE_FULL_CLI` (the M3-MAMA profile), refused while navigating |
| `wp name [n] <name>` | *(ZephCore only, boards with GNSS)* Renames the selected slot or slot `n` without touching the coordinates; same name limits (10 chars, point 1 stays `GPS HOME`). Local-only |
| `get/set nav.interval <min>` | *(ZephCore only, boards with GNSS)* vContact navigation report cadence while `nav start`: `nav.interval: <min> min` or `nav.interval: off`, default 1, allowed 0–1440. The first report goes out on the first fix after `nav start`, then every interval. `0` = off: no vContact nav notices at all (report, wrong way, arrival) — beeps and arrival STOP stay. Local-only |
| `nav.telemetry [on\|off]` | *(ZephCore only, boards with GNSS)* LoRa navigation telemetry to the tracking group (`tracking_group`, default `#tracks`): `nav.telemetry: on (10 min)` or `off`. Default **off**. While `nav start`, sends the start notice (`🚀 Начало навигации к точке` with the point line and, on a fresh fix, the distance line and a maps link) right at `nav start`, the report (`📍 1-GPS HOME` + `📏 2.34 км  СВ  ↗️` + a maps link to the current position) on the first fix and then every `nav.telemetry.interval`, and the arrival message (`🏁 Прибыл!` with the point, travel time, walked distance and a maps link) within 25 m of the point. A periodic report goes out only once the distance to the point has changed by 50 m. On a lost fix one `🛰️ Связь со спутниками потеряна...` notice goes out and sending resumes when the fix returns. Wrong-way and save notices are not sent over LoRa. Local-only |
| `get/set nav.telemetry.interval <min>` | *(ZephCore only, boards with GNSS)* LoRa telemetry cadence in minutes: `nav.telemetry.interval: 10 min`, default 10, minimum 5 (as `tracking.interval`). Local-only |
| `sos` | *(ZephCore only, companion)* Starts an SOS; the reply ends with the group it goes to: `…, group #sos (public)` (`sos.group`) |
| `sos join [<token>\|y]`, `get/set sos.group`, `get/set sos.group.key`, `get/set sos.private` | *(ZephCore only, companion)* The group SOS, the fall alarm and their cancel notices go to (default `#sos`), handled like the tracking group: `#name` public, a bare name private with its own key (`set sos.private 1` mints one and sends the slip to vContact; `set sos.group.key` sets one). `sos join <slip>` previews, `sos join y` switches, reboots and then hands the slip to vContact. Remote: `sos join …` and `get sos.group`; the key commands stay local. Stored in `prefs.json` (`sos_group`, `sos_priv`, `sos_key`). `help sos` |
| `alerts join [<token>\|y]`, `get/set alerts.group`, `get/set alerts.group.key`, `get/set alerts.private` | *(ZephCore only, companion)* The alerts group, which takes the `Отключение!` message before a low-battery power-off (`autoshutdown.alert`; default `#zephcore`), with the commands of the repeaters' `alerts.*`; join as `sos join`. Remote: `alerts join …` and `get alerts.group`. Stored in `prefs.json` (`alr_group`, `alr_priv`, `alr_key`). `help alerts` |
| `tracking join [<token>\|y]` | *(ZephCore only, boards with GNSS; also remote, from a contact with remote CLI permission — the bare form then returns the private group's slip to it)* Join a private tracking group from a `ZJ1…` slip (name + key). Without arguments re-emits the current group's slip (same key, no rotation) to the reply and vContact — for inviting new members when the old message is gone; a public group's slip carries no key, its key derives from the name. With a token, the first call previews the offer — `Join "семья" (key 0f3c…4f60)? To confirm use tracking join y` — the name decoded and the key masked for a voice cross-check; `tracking join y` then creates the group with `tracking.private 1` and reboots so the app reconnects and sees it; after the restart (the next 5 s housekeeping tick; pending in `prefs.json` `grp_ann`) the node hands the new group's slip to vContact, never to the group, to be passed on to the others. The slip is a fixed-mask scramble + CRC-16 + base32 — obfuscation and typo protection, not encryption; the trust boundary is the chat that carries it. `ERROR: bad join token`, `ERROR: no join pending` |
| `tracking [on\|off]` | *(ZephCore only, boards with GNSS)* Periodic position reports to the tracking group. Without arguments reports `tracking: on (10 min), group #tracks (public)` (or `off`, with the same group part). A report goes out when the position moved 25 m over one measurement (measurement to measurement, GNSS speed plays no part); under it the fix is GPS drift. A standstill still beacons — `🅿️ <dur>` with the coordinates every third interval — and the walk that resumes a stand that never beaconned opens with `🅿️ <dur>`. Remote `tracking on|off` and every report run silent. Start notice, summary and a generated key go to vContact as well |
| `get/set tracking.group` | Tracking group name. `#name` is a public channel — its key derives from the name, so the traffic is readable by anyone who knows it; a bare name is a private group with a custom key. `get` shows the form: `tracking.group: #семья (public)`. `set` is local-only and keeps an existing custom key — re-pointing never rotates it |
| `get/set tracking.group.key` | *(local only)* Group key as 32 hex chars (16 arbitrary bytes; it must match on all members). `tracking.group.key: group is public` while the key is still derived from the name; setting one makes the group private. The key must never travel over the air |
| `get/set tracking.private` | *(local only)* `0` — the group is the public `#name` form (key derived from the name); `1` — private: the stored key is used, or a random one is minted and returned in the reply, plus forwarded to vContact as `🔑 Ключ трекинг-группы "name":` and a paste-ready CLI pair (`set tracking.group …` / `set tracking.group.key …`) for the members |
| `get/set tracking.interval` | Report cadence in minutes: `tracking.interval: 10 min`, default 10, minimum 5 |
| `geo on\|off` | *(ZephCore only, boards with GNSS)* Geofence toggle, available from every CLI; with a buzzer it beeps six times and a rising/falling tail (silent remote commands stay silent, as for tracking). `on` keeps the GPS powered at duty 120 s while geo is the only GPS user and checks the distance to the geo point on every fresh fix; `off` returns the GPS to its `gps on\|off` setting and `gps duty` from memory unless tracking, nav or sos still use it. The GPS users (tracking, nav, geo, sos) check each other before powering down; tracking, nav and sos outrank geo — under them `geo on|off` leaves the GPS and duty alone. The toggle persists across reboots: at boot a stored `on` re-pins the duty, and the first fix reports the zone state once — `✅ Вернулся в геозону` when inside, `🚪 Вышел из геозоны` when beyond. Refused only while a point save is running. On leaving the zone (the first fix beyond the radius) and on returning (below radius − 50 m; on radii under 100 m the hysteresis clamps to half the radius, so a 50 m zone can still re-enter) one message each goes to the tracking group over LoRa only, hidden — it never appears in the outgoing group feed and has no vContact path: `🚪 Вышел из геозоны` / `✅ Вернулся в геозону` with `📐 <radius>`, `📏 <distance>` and a maps link. No local signal. The point and radius persist |
| `geo log` | *(ZephCore only, boards with GNSS)* Last zone return and exit with timestamps: `last in: 22.12.2006 17:44:22; out: 22.12.2006 17:50:03` (local time per `tz.offset`; `-` until the first event) and today's stats — `today: outside 2ч15м; in 3, out 3` (time outside the zone since the local day change and the day's in/out counts; the boot zone report is not counted). Reachable from remote CLI. Stamps and stats persist across reboots |
| `geo save` / `set geo.center` | *(ZephCore only, boards with GNSS)* Saves the current GPS fix as the geofence center (the two spellings are one command), plays the save melody, the same wait-for-fix capture as `wp save` (5 min timeout). Runs from a remote contact too; refused while navigating, saving another point or while tracking. Until first saved the point is the home-slot default `43.24112,76.92730` |
| `get geo.center` / `set geo.center <lat>,<lon>` | *(ZephCore only, boards with GNSS)* Reads or writes the geofence center by hand: `geo.center: 43.24112,76.92730 (saved)` or `(default)`. Example: `set geo.center 43.241117,76.927301`; it plays the save melody too. This is the only coordinate edit reachable from remote CLI |
| `get/set geo.radius <m>` | *(ZephCore only, boards with GNSS)* The zone radius **in meters**, one global value: `geo.radius: 200 m (50..50000)`, default 200, range 50–50000. Changing it re-arms the check. Local-only (the radius stays off the remote CLI; `set geo.point` is the remote edit path) |

---

## Observer (ZephCore only)

The observer role (ESP32, `boards/common/observer.conf`) has its own CLI and, apart from `reboot` and `erase`, none of the commands in the other sections: no `ver`, `set radio` or `set tx`. USB serial only — an observer never transmits, so there is no remote admin. A `get` replies with the bare value, without the `> ` prefix; a `set` echoes `key=value`; errors start with `ERR`. Every `set` is saved and applied at once, with no reboot.

| Command | Description |
|---------|-------------|
| `help` | Status banner (node, key, radio, WiFi and MQTT state) followed by the command list. Also printed at boot |
| `reboot` | Restart the node. Replies `OK - rebooting`, as on a repeater |
| `erase` | Factory reset, as on a repeater: erases the whole LittleFS volume (identity, name, radio, WiFi and MQTT settings) and restarts onto defaults. Replies `File system erase: OK - rebooting` |
| `get role` | `observer` |
| `get name` | Node name. Default `Observer-XXXXXXXX` |
| `get board` | Board name |
| `get version` | Firmware version and build date |
| `get public.key` | Node's public key as hex |
| `get radio` | `freq=<MHz> bw=<kHz> sf=<n> cr=<n> tx=<n>dBm` — not the comma form the other roles use |
| `get lat` / `get lon` | Configured position, six decimals, or `(not set)` |
| `get wifi.ssid` | Configured WiFi network, or `(not set)` |
| `get wifi.status` | `connected` or `disconnected` |
| `get mqtt.status` | `connected` or `disconnected` |
| `get mqtt.host` / `get mqtt.user` / `get mqtt.iata` | The saved value, or `(not set)` |
| `get mqtt.port` | Broker port (default 8883) |
| `get mqtt.tls` | `0` or `1` (default 1) |
| `set name <name>` | Node name |
| `set freq <mhz\|hz>` | 300–1000 MHz; a value above 1000000 is read as Hz (`869618000`) |
| `set sf <7-12>` | Spreading factor |
| `set bw <idx\|khz>` | Index `0`–`5` = 125, 250, 500, 62.5, 41.7, 31.25 kHz; any other number is kHz and must be a LoRa bandwidth: 7.8, 10.4, 15.6, 20.8, 31.25, 41.7, 62.5, 125, 250 or 500 kHz (LR1110 boards start at 10.4, LR2021 boards at 31.25 and also take 203, 406, 812 and 1000, SX127x boards start at 62.5). Any other value is refused |
| `set cr <5-8>` | Coding rate |
| `set lat <-90..90>` / `set lon <-180..180>` | Position in decimal degrees. Once a position is set and the name is no longer the default, the observer publishes its own advert to MQTT |
| `meshtimesync [on\|off]` | Mesh clock consensus correction; bare: state and dry-run, same format as on a repeater. See `MESHTIMESYNC.md` |
| `set wifi.ssid <name>` | WiFi network; reconnects WiFi |
| `set wifi.psk <password>` | WiFi password; reconnects WiFi. There is no `get` for it |
| `set mqtt.host <host>` | MQTT broker host; reconnects MQTT, as do the four below |
| `set mqtt.port <port>` | 1–65535 |
| `set mqtt.tls <0\|1>` | TLS off or on |
| `set mqtt.user <user>` | MQTT username |
| `set mqtt.password <pass>` | MQTT password. There is no `get` for it |
| `set mqtt.iata <code>` | Location code used in the MQTT topics (e.g. `BUD`); rebuilds the topics and reconnects MQTT |

---

## `get` — Read Configuration

| Command | Returns |
|---------|---------|
| `get name` | Node name |
| `get role` | Firmware role: `repeater` or `room_server` (companion builds report `companion`) |
| `get repeat` | Forwarding enabled: `on` or `off`. On a companion this is off-grid mode ([OFFGRID.md](OFFGRID.md)): `on` only while repeat is set and the node is on an off-grid frequency |
| `get radio` | Radio params as `freq,bw,sf,cr` — the same comma-separated form `set radio` takes, so a reply can be edited and sent straight back |
| `get freq` | Frequency in MHz |
| `get freqerr` | *(ZephCore only)* Carrier frequency error measured on received packets: `mean N Hz, min A, max B, K pkts`. **LR2021 only** — other radios answer `not available`. Purely diagnostic; nothing acts on it. **The mean only approximates *this* node's reference error once it is averaged over many different peers** — their individual errors cancel, ours does not — so read `K` and the min/max spread before believing it: a tight spread over a handful of packets is one chatty neighbour, not a population. Small values are the expected answer and mean there is nothing to do; LoRa tolerates carrier error up to roughly a quarter of the bandwidth before sensitivity suffers, so at BW 62.5 kHz a few hundred Hz is noise. If it is kHz-scale the correction is board-dependent: XTAL parts have `SetXoscCpTrim`, but **TCXO parts have no chip-side trim at all** (DS §6.11.4: "If a TCXO is configured, this command has no effect"), leaving only a software offset to the programmed frequency. Values beyond ±200 kHz are discarded by the driver and warn once — the field is decoded from three `GetLoraPacketStatus` bytes that DS rev 2.1 does not document, so implausible readings are evidence the field is not real on that firmware rather than a genuine measurement. Reset by `clear stats`. |
| `get tx` | TX power in dBm |
| `get lat` | Stored latitude |
| `get lon` | Stored longitude |
| `get dutycycle` | Duty cycle as percentage (e.g. "50.0%") |
| `get af` | Raw airtime factor value |
| `get txdelay` | *(ZephCore)* Contention estimate (copies heard per forward) and the LBT slot window it sizes, e.g. `> slots (est=4.2 win=10)`. Forwards and retries after a busy channel wait a random number of slots from the window; it is 10 slots, more on dense sites (up to 64) |
| `get rxdelay` | *(deprecated)* Always returns "adaptive (rxdelay deprecated)" |
| `get direct.txdelay` | *(deprecated)* Always returns "adaptive (direct.txdelay deprecated)" |
| `get flood.max` | Max flood retransmit hops |
| `get flood.max.unscoped` | Max retransmit hops for un-scoped floods |
| `get flood.max.advert` | Max retransmit hops for ADVERT floods |
| `get flood.advert.interval` | Flood advertisement interval in hours |
| `get advert.interval` | Local advertisement interval in minutes |
| `get advert.loc` | Location advertising policy: `none`, `share` or `prefs` (the setting `gps advert` shows; as upstream `bed72861`) |
| `get allow.read.only` | *(room server only)* Whether read-only clients are allowed |
| `get guest.password` | Guest access password |
| `get owner.info` | Owner/contact info (pipes `\|` display as newlines) |
| `get int.thresh` | Interference threshold |
| `leds` | *(ZephCore only, boards with an LED)* Bare `leds [on\|off]`: LED master switch, `on` or `off` |
| `get leds.radio` | *(ZephCore only, boards with an LED)* Activity-LED mode: `tx`, `rx`, `all` or `off`. Appends `(no radio LED on this board)` where the board has neither a `lora-tx-led` nor a `lora-tx-pwm-led` alias |
| `get leds.hb` | *(ZephCore only, boards with an LED)* Heartbeat-LED mode: `all`, `hb`, `unread` or `off`. Appends `(no heartbeat LED on this board)` where the board has neither `led0` nor `led1` |
| `get leds.brightness` | *(ZephCore only, boards with an LED)* Brightness of a PWM-capable heartbeat/activity LED, `0` to `100` as a percentage. Boards without a `heartbeat-pwm-led` / `lora-tx-pwm-led` alias still report a value (nothing reads it) |
| `buzz` | *(Companion and room server)* Buzzer/vibration mode as `<n> (<name>)`: `0 (silent)`, `1 (sound+vib)`, `2 (vibrate)`, `3 (sound)`; upstream's companion replies `> on` / `> off` to `get buzzer`. Typed `get buzzer` / `set buzzer` reply `Error: use buzz [on|off]`, with `vibrate|sound` too where there is a motor (until 2026-12-28 they worked on the room server and `get buzzer` on the companion). Not on repeater builds. |
| `get agc.reset.interval` | Removed — replies `Removed - Automatic AGC reset is on`. Periodic AGC recalibration was deleted (it reset the noise floor to its unseeded sentinel on every fire). Use `set rxduty` to cut RX current. |
| `get multi.acks` | Extra ACK transmit count (`0` or `1`, default `1`) |
| `get path.hash.mode` | Path hashing algorithm: `0`, `1`, or `2` |
| `get loop.detect` | Loop detection level: `off`, `minimal`, `moderate`, or `strict` |
| `get twin.guard` | *(ZephCore only, repeater and forwarder)* Twin guard state and the damaged flood copies it has not forwarded since boot or `clear stats`: `> on, 123 refused`. Room servers and companions answer `unknown config` |
| `get radio.rxgain` | RX gain boost: `on` or `off` |
| `get radio.fem.rxgain` | External FEM's LNA in the RX path: `on` (through the LNA) or `off` (bypassed). Default `on` |
| `get rxduty` | *(ZephCore only)* RX duty cycle mode: `0` or `1` |
| `display.rotate` | *(ZephCore only)* Bare `display.rotate [on\|off]`: panel 180-degree rotation: `0` or `1`. Reports the **live panel state**, not the stored byte — the two differ only when a rotation was refused, which is the case worth seeing. Boards whose panel cannot rotate reply `unsupported (panel cannot rotate)` |
| `input.rotate` | *(ZephCore only)* Bare `input.rotate [on\|off]`: joystick/D-pad axis swap: `0` or `1` |
| `get bl.timeout` | *(ZephCore only, boards with a separate backlight)* Backlight auto-off window in seconds; `0` = backlight off |
| `get bl.brightness` | *(ZephCore only, boards with a PWM backlight: `disp_backlight_pwm`)* Backlight brightness while lit, `1`..`100` % |
| `get bl.night` | *(ZephCore only, boards with a PWM backlight: `disp_backlight_pwm`)* Backlight brightness at night (`nightmode`), `1`..`100` % |
| `get night.start` / `get night.end` | *(ZephCore only, a companion with a buzzer or a separate backlight)* The night of `nightmode`, local `HH:MM` |
| `bl.wrist` / `bl.tap` | *(ZephCore only, a watch with an accelerometer — ThinkNode M8; `bl.tap` needs an SC7A20 for its 400 Hz)* Bare `bl.wrist [on\|off]` / `bl.tap [on\|off]`: whether a wrist raise / a double tap lights the display: `on` or `off` |
| `alarm [1-5]` / `get alarm.<n>` / `get alarm.<n>.days` / `get alarm.<n>.name` / `get alarm.<n>.melody` | *(ZephCore only, companion with a buzzer: a watch — ThinkNode M1, M5, M8 — or a board without a display with an RTC chip — ThinkNode M3, Muzi Works R1 Neo, MeshTracker X1)* Bare `alarm` lists the five alarms, one line each, without the names: `1 on 7:30 weekdays melody 1`; `alarm <n>` that one's line with its name; `get alarm.<n>` its time `7:30`, `.days` its repeat, `.name` its name, `.melody` its tune `1`..`5` |
| `get bl.charge` | *(ZephCore only, boards with the charge light: `CONFIG_ZEPHCORE_UI_CHARGE_BREATH`, on by default with a PWM backlight and no LED; ThinkNode M8)* The charge light: `fade`, `on` or `off` |
| `get clock.format` | *(ZephCore only, the companion of a watch board: `CONFIG_ZEPHCORE_WATCH`, ThinkNode M1, M5, M8, LilyGo T-Echo)* The clock face's clock: `24` or `12` |
| `get date.format` | *(ZephCore only, the companion of a watch board: `CONFIG_ZEPHCORE_WATCH`, ThinkNode M1, M5, M8, LilyGo T-Echo)* The clock face's date: `dd.mm.yyyy` or `yyyy-mm-dd` |
| `get clock.snooze` | *(ZephCore only, boards with the alarm clocks)* How long a snoozed alarm waits, `> 5 min` |
| `get clock.timeout` | *(ZephCore only, the companion of a watch board: `CONFIG_ZEPHCORE_WATCH`, ThinkNode M1, M5, M8, LilyGo T-Echo)* Seconds without a key press before the clock face, or `off` |
| `get tz.offset` | Display timezone: hours from UTC, `-12`..`14` in quarter hours, printed exactly (`0.0` = UTC, `2.0`, `-3.5`, `5.75`) |
| `get gps duty` | *(ZephCore only)* Now-effective GPS duty interval in seconds (`always on (0)` when continuous) |
| `get gps standby` | *(ZephCore only)* GPS standby threshold in seconds (see `set gps standby`) |
| `get gps diag` | *(ZephCore only)* Read-only; armed by `gps diag on`. What the last GPS module-configuration attempt did — which path ran, bytes sent, and tracked satellites per constellation. See **GPS configuration diagnostics** in the GPS section for the field reference |
| `meshtimesync` | *(ZephCore only)* Bare `meshtimesync [on\|off]`: mesh time-sync state + live dry-run: on/off, eligible voter count, votes for/against, consensus skew and radius, would-be verdict (`ok`/`in-band`/`step±N`/`abstain (reason)`/`hold (reason)`; a recent clock set — manual or GPS — shows as `hold (suppressed)`, and a backward step a forward-only role would refuse is annotated `(skipped: forward-only)`), step counters, suppression countdown, and a per-sender evidence table (`prefix hops count skew E`, `E` = counted toward the verdict above). Entries that count print first, so a size-capped reply never hides the ones that explain the summary; if the table doesn't fully fit, a trailing `+N more` shows how many were left out. Sensing runs even while off, so this works as a dry-run before enabling. Over remote admin the reply is truncated to the packet size (summary always fits); the full table needs the USB CLI. |
| `get probe.interval` | *(ZephCore only)* Seconds between periodic radio measurements (noise-floor sample + CAD probe). 0 = CAD probing off |
| `get loop.wakes` | *(ZephCore only)* Debug builds only (`CONFIG_ZEPHCORE_LOOP_WAKE_STATS`, on in `debug.conf`). Event-loop wakes since boot: `wakes=N up=Ss` then a count per event bit (`bN=`, the role's `MESH_EVENT_*` bit numbers; one wake can carry several bits). Wakes per second = wakes / up. Read it twice and take the difference to measure a window. |
| `get mem [<n>]` | *(ZephCore only)* Builds with `CONFIG_ZEPHCORE_MEM_STATS` only (off by default, also in `debug.conf`). One line per call, `n` counting from 0 (the default): first the threads, `t <n> <name> prio=<p> size=<stack bytes> peak=<used> free=<unused>`, then the kernel heaps, `h <n> <address> size=<bytes> alloc=<now> peak=<max>`, then `end`. For sizing stacks and heaps against measured use; resolve a heap address with `nm` on `zephyr.elf`. |
| `get dc.restarts` | *(ZephCore only)* Duty-cycle re-arm counter — RxTimeout re-arms **plus** parked-RX watchdog recoveries, sharing one total. **Read it as a rate: divide by uptime.** A bare count is not interpretable, and the two sources it merges cost very differently. An RxTimeout re-arm is ~7 ms of deaf time (the `Calibrate(ALL)` gap in the driver's `restart_rx`) after which the chip returns to duty cycle immediately — packets, not power. A watchdog recovery means the chip sat parked in *full RX* for one to two watchdog periods (`2·(preamble+8)` symbols, floored at 250 ms) — power, not packets, since parked RX still receives. The counter cannot tell you which, so read the worst case. **Measured normal: ~250/hr on a high site at SF8/BW 62.5** (one every ~14 s), where the worst case — every event a park — costs about 3.5% of the duty cycle's savings. Nothing to act on below roughly **2000/hr**; above that the parked-RX share starts eating a meaningful fraction of the saving and it becomes worth splitting the counter to find out. A high rate means the preamble detector is tripping without a decodable packet following, which on an elevated site is usually distant marginal traffic rather than interference — cross-check `get cad.stats`, whose adaptive detPeak offset rises independently in a genuinely busy RF environment. Reset by `clear stats`. |
| `get lbt.cadsym` / `set lbt.cadsym <4\|8\|16>` | *(ZephCore only, LBT-logging builds: `lbt_logging.conf`)* LBT CAD length in symbols, for trials. RAM only; a reboot returns to 4. The node caps it so 8 preamble symbols remain (4 only at SF9 and above), the backoff slot follows it, and setting it resets the `get cad.stats` probe statistics. |
| `get cad` | Always `on` — ZephCore performs CAD/LBT unconditionally and has no enable knob. Kept as a boolean reply for Arduino MeshCore app compatibility; the real status lives in `get cad.stats`. |
| `get cad.auto` | *(ZephCore only)* Whether the adaptive-CAD staircase is acting on probe statistics (`on`/`off`). Set with `set cad.auto`. |
| `get cad.offset` | *(ZephCore only)* Operating detPeak offset from the chip family's per-SF/per-bandwidth base, signed. Also shown as `o` in `get cad.stats`, alongside the absolute peak it resolves to. |
| `get cad.ceiling` | *(ZephCore only)* Seconds a packet may be held back by listen-before-talk before it is sent without it. Set with `set cad.ceiling`. |
| `get cad.busycap` | *(ZephCore only)* Faint-tolerance / airtime cap in percent, or `0 (off)`. Also shown as `bc` in `get cad.stats`. |
| `get cad.stats` | *(ZephCore only)* Adaptive-CAD status: header (`a` auto on/off, `o` operating detPeak offset, `pk` absolute peak with family base, `sp` noise-floor RSSI burst quality as `mean-spread-dB/zero-spread-%` (plus `(burst-count rN/bN/aN/dN/cN/lN)` on the local USB console, omitted over the air to protect the 161 B reply budget, where `r` is completed RSSI reads, `b` reads the chip refused as busy, `a` bursts abandoned because of one, `d` attempts turned away before a burst even started by the duty-cycle sleep window, `c` bursts read a second time because they were a seed or 6 dB or more below the floor (the RSSI start-up dip after a receive restart), and `l` bursts dropped because even the second read lay below thermal noise — on a healthy radio `b`/`a` stay at 0, and a large `a` against a near-zero burst count is the signature of a sampler being refused rather than one losing the odd read) — a non-zero mean proves the 8 reads are independent however high the share climbs; only mean `0.0` with a high share indicts the sampler. See `ADAPTIVE_CAD.md`. `bc` busy cap), then a 3-rung window around the operating offset (`*` marks it) with probe/busy/fp/tp/u counts and false-positive rate — the three levels the knee controller reads. `u` is busy probes after which a preamble or header was seen but nothing decoded: a real transmitter, not counted as a false positive. Probing runs even while `cad.auto` is off (dry-run), so this is the observation tool for picking a site-appropriate detPeak. See `ADAPTIVE_CAD.md`. Not available on SX127x boards (no hardware CAD). |
| `get lbt.stats` | *(ZephCore only)* Listen-before-talk outcomes, one line: `streak` how long LBT has been refusing every transmit right now and `max` the longest such run, `ref` refusals since the last transmit that got out after a clear CAD (counted only; the retry is a random 1-10 slots, counted from the end of the reception the node was waiting for). Then per attempt: `clr` CAD clear and transmitted, `busy` CAD busy with its share of `clr`+`busy`, `rx` busy verdicts followed by a reception within one max-length packet (the busy was real; it undercounts, since a packet whose preamble was missed cannot be decoded), `err` driver errors, `gate` attempts refused before the driver (radio not ready, receiving, previous transmit still ending), `slot` the retry slot width (one CAD + 3 ms), `cad` the CAD length in symbols (4 by default), `ceil` sends made without LBT past `cad.ceiling`. A busy is not transmitted over; it is re-queued and retried a random number of slots after the reception it heard ends, until `cad.ceiling`. SX127x boards show `lbt:none` (no hardware CAD). Reset by `clear stats`. |
| `get extra.sf` | LR2021 side detectors: the extra spreading factors currently received alongside `sf`, comma-separated (bare, no `> ` prefix), or `No extra SF configured`. Reflects the saved prefs, not what the chip accepted — if the set became invalid after an `sf`/`bw` change it is reported here but was refused at boot (a `WRN` line says so). |
| `get adc.multiplier` | Battery voltage ADC calibration multiplier |
| `get bootloader.ver` | Bootloader version string |
| `get pm` | *(ZephCore only)* ESP32 light-sleep builds: `> on asleep P% sleeps S/E wake tT gG wW oO radioR btnB [win Ns]` (`off` when powersaving is off): powersaving state, share of uptime asleep, sleeps taken out of light-sleep entries, wake causes (RTC timer, GPIO, WiFi, other), sleeps that ended with the radio IRQ / user button active, and the console window left. Radio wakes should track the packets the node hears. WiFi wakes are the beacons an associated station (the uplink) wakes for: about ten a second on most access points, none without the uplink. Other builds: `Error: no light sleep on this build` |
| `get pwrmgt.support` | `> supported` on nRF52 (VBUS detection, boot voltage), else `> unsupported` — upstream's reply |
| `get pwrmgt.source` | nRF52: `> external` (VBUS present) or `> battery`; elsewhere `ERROR: Power management not supported` |
| `get pwrmgt.bootreason` | `> Reset: <cause>; Shutdown: <reason>`. The cause is this boot's hardware reset cause as labels (`PIN`, `SOFTWARE`, `BROWNOUT`, `POR`, `WATCHDOG`, `LOWPOWER` for a wake from System OFF, ...), followed by `(crash <K_ERR> in <thread>, pc 0x...)` when the previous run ended in a fatal error and rebooted — resolve the pc with `addr2line` against the same build. The shutdown reason is `User Request`, `Low Voltage` or `None` |
| `get pwrmgt.bootmv` | nRF52: battery voltage sampled at boot, `> <mV> mV` |
| `chargewait` | *(repeater)* Wait for charge: `chargewait: off (<mV> mV)`, `chargewait: on, <mV> mV`, or `chargewait: on, <mV> mV, waiting until <n>%` while the wait is on |
| `get chargewait.threshold` | *(repeater)* Wait-for-charge threshold: `chargewait.threshold: <mV> mV` |
| `autoshutdown` | Low-battery power-off: `autoshutdown: on, <mV> mV` or `autoshutdown: off (<mV> mV)` (the threshold `on` would apply); the companion appends its alert and group: `, alert on, group #zephcore (public)` (`autoshutdown.alert`, `alerts.group`). Companion and the server roles; on the server roles it also answers over the remote CLI (`help bat`) |
| `get public.key` | Node's public key as hex. **Not** USB-only — it is answerable over remote admin, matching Arduino MeshCore. A public key is broadcast in every advert, so there is nothing to gate. |
| `get prv.key` | *(USB only)* Node's private key as hex — the 128-char expanded form, the same one `set prv.key` takes |

---

## `set` — Write Configuration

Changes are persisted immediately unless noted. Some require a reboot.

*(ZephCore only)* **The literal `default` is accepted by every `set` that takes a number or an
on/off value**, and restores that setting to what a factory-fresh node boots
with — e.g. `set probe.interval default`, `set tx default`, `set cad.auto
default`. The values come from `initNodePrefs()` (`helpers/NodePrefs.h`), so the
keyword cannot drift from the real defaults. `set radio default` restores all
four radio parameters together, since they are one interop-critical set.

> [!NOTE]
> Before 1.17.4 these setters used `atoi()`/`atof()`, which turn any
> non-numeric text — `default` included — into `0`. On the knobs where `0` is
> itself legal and means "off" (`probe.interval`, `cad.busycap`, `flood.max`,
> `rxduty`) that silently disabled the feature and still answered `OK`.
> Unparseable input is now rejected with an error instead.

| Command | Constraints | Description |
|---------|-------------|-------------|
| `set name <name>` | No `[ ] \ : , ? *` | Set node name |
| `set repeat <on\|off>` | | Enable or disable packet forwarding. **Companion:** off-grid mode, the same as the display toggle ([OFFGRID.md](OFFGRID.md)), local only and applied at once. `on` moves the node to the nearest of 433.000 / 869.495 / 918.000 MHz and starts forwarding; `off` returns to the frequency it left. A node already on an off-grid frequency stays there both ways. BW, SF, CR and TX power are not touched; the frequency move resets the learned CAD offset. On repeaters and room servers with off-grid it runs from the remote CLI too. Replies `OK - repeat is now ON (869.495 MHz)`, or `Error: no off-grid frequency for this band` on a 2.4 GHz preset. `set radio` / `set freq` to any other frequency turns it off |
| `set radio <freq>,<bw>,<sf>,<cr>` | freq 150–2500, bw a LoRa bandwidth: 7.8, 10.4, 15.6, 20.8, 31.25, 41.7, 62.5, 125, 250 or 500 kHz (LR1110 boards start at 10.4, LR2021 boards at 31.25 and also take 203, 406, 812 and 1000, SX127x boards start at 62.5). Any other value is refused, sf 5–12, cr 5–8 | **Comma-separated**, not space-separated — spaces parse as a single argument and the command is rejected. Set radio params *(reboot required)*. If freq, bw or sf actually changed, this also performs a full `set cad.reset` and replies `OK - reboot to apply (CAD reset)` — the learned detPeak offset and its probe statistics belong to the old preset. The radio keeps running the old preset, at its learned offset, until the reboot; CAD adaptation is suspended in the meantime so it cannot re-dirty the reset. A cr-only change resets nothing. |
| `set freq <mhz>` | 150–2500 *(USB only)* | Set frequency alone *(reboot required)*. Same CAD reset as `set radio` when the frequency actually changes. On LR2021 boards a frequency at or above 1500 MHz also moves the radio to its 2.4 GHz front end — see the note below the table. |
| `set tx <dbm>` | −9 to board max (default 30) | Set TX power |
| `set lat <latitude>` | | Set stored latitude |
| `set lon <longitude>` | | Set stored longitude |
| `set dutycycle <pct>` | 10–100 | Set duty cycle percentage (converted to airtime factor internally as `(100/pct)-1`). Default 50% (`af 1`) on every role. The floor is 10%, not Arduino's 1%: the stored airtime factor is bounded to 0–9 on load, so a lower duty cycle would run until the next reboot and then silently become 10%. |
| `set af <value>` | float, 0–9 | Set raw airtime factor directly. Out-of-range values are rejected: the duty cycle is computed as `100/(af+1)`, so `af = -1` is a divide-by-zero and `af < -1` wraps negative. |
| `set txdelay <value>` | | Accepted for prefs compatibility — **ignored** (txdelay is adaptive) |
| `set rxdelay <value>` | | Accepted for prefs compatibility — **ignored** (rxdelay is adaptive) |
| `set direct.txdelay <value>` | | Accepted for prefs compatibility — **ignored** (direct.txdelay is adaptive) |
| `set flood.max <count>` | 0–64 | Maximum flood retransmit hops (default 32 on a repeater, 64 elsewhere) |
| `set flood.max.unscoped <count>` | 0–64 | Hop limit for un-scoped floods only, including transport floods with code `0` (default 64 = same as flood.max); scoped/transport floods still use flood.max |
| `set flood.max.advert <count>` | 0–64 | Hop limit for ADVERT floods only (default 8); curbs advert churn independent of flood.max |
| `set flood.advert.interval <hours>` | `0` (off) or 3–168 | How often the repeater floods its own advertisement (default 24 h on a repeater, 47 h on a room server). `0` disables periodic flood adverts. With `advert.interval` also `0` the repeater is hidden: it stops answering node discovery requests (`discover.neighbors`, the app's discover) as well. |
| `set advert.interval <mins>` | `0` (off) or min–240 | How often the repeater sends local (zero-hop) advertisements. Default 180 on a repeater; `0` — the room server default — disables them. Stored halved (the pref holds minutes/2), so odd values round down. |
| `set advert.loc <none\|share\|prefs>` | default **prefs** | Location in adverts: `none` leaves it out, `share` sends the live GPS position, `prefs` the stored `lat`/`lon`. The same setting as `gps advert <policy>`, available on every board (upstream `bed72861`); `Error, invalid policy` for anything else. Persisted. |
| `set allow.read.only <on\|off>` | | *(room server only)* Allow or deny read-only client connections |
| `set guest.password <pwd>` | | Set guest access password |
| `set owner.info <text>` | Use `\|` for newlines | Owner/contact information |
| `set int.thresh <value>` | | Interference detection threshold |
| `buzz on\|off\|vibrate\|sound` | | *(Companion and room server; upstream's companion has `set buzzer on\|off`)* `on` sound + vibration, `off` silent, `vibrate` vibration only, `sound` sound only; the last two need both a buzzer and a vibration motor (MeshTracker X1), else `Error: no vibration motor on this board - use on or off` (`no buzzer` on the T-Impulse Plus). Applied live and persisted. On a companion also over the air from a contact with remote CLI permission. Not on repeater builds. |
| `leds [on\|off\|1\|0]` | default **on** | *(ZephCore only, boards with an LED)* Master switch for every LED on the node, applied live and persisted: heartbeat, unread-message and LoRa TX-activity LEDs, plus the message and shutdown flashes. Works on every role, including headless repeaters where the TX LED is the only one that ever lights. Does **not** cover the display backlight, which is a separate UI brightness setting, nor the charge indication on USB (ThinkNode M3/M6, XIAO nRF52840, T1000-E, T-ECHO), which shows even with `leds off`. |
| `set leds.radio <tx\|rx\|all\|off>` | default **tx** | *(ZephCore only, boards with an LED)* What the LoRa activity LED reacts to, applied live and persisted. `tx` lights it for the duration of each transmit (the behaviour before this setting existed), `rx` gives a 30 ms blink per valid packet received, `all` does both, `off` keeps it dark. Sits **below** `leds`: the master switch off keeps it dark whatever this says. Only boards defining a `lora-tx-led` or `lora-tx-pwm-led` alias have this LED; elsewhere the value is stored but does nothing, and the reply says so. |
| `set leds.hb <hb\|unread\|all\|off>` | default **all** | *(ZephCore only, boards with an LED)* What the heartbeat LED reacts to, applied live and persisted. `all` is the 4 s liveness tick that widens from 20 ms to 200 ms while messages are unread (the behaviour before this setting existed), `hb` never widens, `unread` stays dark until there are unread messages, `off` keeps it dark. The immediate flash on a received message (button-UI companions, while no app is connected) follows the same setting: it fires in `all` and `unread` only, so `hb` and `off` stay silent on messages. The shutdown flash is not affected by this setting. Also sits below `leds`. See the LED-topology notes below for what this does on single-LED boards. |
| `set leds.brightness <0-100>` | default **100** (**10** on `sensecap_solar`) | *(ZephCore only, boards with an LED)* Brightness of a PWM-capable heartbeat/activity LED, applied live and persisted, `%` suffix accepted. Only boards defining a `heartbeat-pwm-led` or `lora-tx-pwm-led` alias have a dimmable LED; elsewhere the value is stored but has no effect. The default applies only to a node with no saved value; a board picks its own with `CONFIG_ZEPHCORE_LED_DEFAULT_BRIGHTNESS`. Also sits below `leds`. |
| `set agc.reset.interval <ms>` | Accepted, ignored | Removed — replies `Removed - Automatic AGC reset is on`. The prefs byte is still read and written so the on-flash layout stays byte-exact, but nothing acts on it. |
| `set multi.acks <0\|1>` | default **1** | Enable extra ACK transmits |
| `set path.hash.mode <mode>` | 0, 1, or 2 | Path hashing algorithm |
| `set loop.detect <mode>` | `off`, `minimal`, `moderate`, `strict` | Loop detection sensitivity |
| `set twin.guard <on\|off\|default>` | default **on** | *(ZephCore only, repeater and forwarder)* Do not forward a damaged copy of a flood this repeater already forwarded: same type and length as a payload forwarded in the last 60 s, 1-24 bits different, and that payload heard at least twice from other repeaters. The LoRa CRC lets some errors in a packet's last two bytes through, and each such copy would otherwise flood the whole mesh as a new packet. Encrypted packet types only (messages, channel messages, requests, responses, logins, path returns). Applies at once; saved in `prefs.json` |
| `set radio.rxgain <0\|1\|on\|off>` | | RX gain boost, applied live. Replies `Error: unsupported` on radios without RX boost (SX127x); the pref is still saved. |
| `set radio.fem.rxgain <0\|1\|on\|off>` | default **1** | Routes receive through the external FEM's LNA (`1`) or around it via the FEM's bypass path (`0`), applied live. Sensitivity for battery life — `0` costs roughly 17 dB and saves the LNA's supply current. Transmit, and the driver's idle/sleep gating of the FEM, are unaffected either way. Supported only where the FEM's receive path is software-selectable and that select line is wired to the radio node as `lna-bypass-gpios` — today the KCT8103L boards, `heltec_t096`, `heltec_wireless_tracker_v2`, `heltec_wifi_lora32_v43` and `heltec_wifi_lora32_v4_r8`. Every other board reports `Error: unsupported`: `heltec_wifi_lora32_v4`'s GC1109 has no receive-path select (its CPS is don't-care in RX, same as MeshCore); `station_g2`, `gat562_30s`, `ikoka_nano_30dbm` and `promicro_sx1262` have only the DIO2/TXEN/RXEN transmit-receive switch; `rak3401_1watt`'s SKY66122 is enabled by a standalone always-on regulator outside the radio node; and non-SX126x radios (LR1110, LR2021, SX127x) never implement it. The pref is still saved when unsupported. **Do not expect the FEM's chip-enable to be the knob** — deasserting `antenna-enable-gpios` in RX shuts the part down and takes the through path with it (~69 dB measured on a V4.3), which is what 1.17.2 did before this moved to `lna-bypass-gpios`. |
| `set rxduty <0\|1\|on\|off>` | | *(ZephCore only)* RX duty cycle mode *(reboot required)*. Window timing auto-sized per SF/BW/preamble from the SX126x datasheet constraints (boot log line `rxduty:` shows the result). Zero-loss guarantee assumes senders on preamble-32 firmware (current MeshCore at SF≤8); legacy preamble-16 senders are only caught ~50% worst-phase — keep off until the local mesh has converted. Presets with 16-symbol preambles (SF≥9) fall back to continuous RX automatically. |
| `display.rotate [on\|off\|1\|0]` | default **0** | *(ZephCore only)* Rotate the display 180 degrees, for cases and upgrade kits that mount the screen upside down (e.g. the Meshnology N37E for the Wio Tracker L1). Applied live — the driver flips the panel's `SEGMENT_MAP` and `COM_OUTPUT_SCAN`, two bytes on the wire, and the next frame comes out rotated with no redraw and no per-frame cost. **Full-height SSD1306 and SH1106 panels and SSD16xx e-paper support this** (`rak4631`, `gat562_30s`, `heltec_wifi_lora32_v4`/`v43`/`v4_r8`, `lilygo_t3s3`, `station_g2`, `wio_tracker_l1`); every other panel replies `Error: this panel cannot rotate` and the pref is **not** saved, so a stored value can never disagree with what the screen shows. `lilygo_timpulse_plus` is excluded despite being an SSD1306: its 64x32 glass is windowed into a 128x64 controller at `page-offset 4`, and the COM-scan reversal flips the controller's whole range, which would move the image off the bonded region. SSD16xx e-paper (ThinkNode M1, M5, M8, T-Echo) rotates too: the turn is 180 degrees from the panel's devicetree `rotation` (the driver's RAM entry mode; the framebuffer layout is the same both ways) and the next frame goes out as a full refresh; on the M8 it is also НАСТРОЙКИ → Спец. возможности → Поворот. |
| `input.rotate [on\|off\|1\|0]` | default **0** | *(ZephCore only)* Swap the joystick/D-pad axes — up/down and left/right — to match an upside-down mount. Applied live. Deliberately **separate** from `display.rotate`: a case can flip the screen without moving the stick, and boards whose panel cannot rotate can still need the axis swap. Works on every board with directional input, in both the joystick UI and the button UI (where it swaps page-prev/page-next and reverses a rotary encoder's turn; on a watch the CLOCK page's Спец. возможности → Энкодер sets it). Non-directional keys, tap codes and long-press gestures are unaffected. |
| `set bl.timeout <0-3600>` | default **10** s | *(ZephCore only, boards with a separate backlight: `disp_pwr_enable` in the devicetree)* Seconds the backlight stays lit after the last key press, applied live and persisted. `0` keeps it dark; a non-zero value is also remembered as the window `bl on` restores. |
| `bl [on\|off]` | | *(ZephCore only, same boards)* Backlight switch, the CLI twin of the BACKLIGHT page and shaped like `leds [on\|off]`: bare `bl` replies `> on (5 sec)` or `> off (5 sec)` — the window, which while off is the one `bl on` restores; `off` remembers the current window and sets `bl.timeout` to `0`; `on` restores the remembered window (the board default if none) and lights the backlight. Persisted; replies `OK - bl on (5 sec)` / `OK - bl off (5 sec)`. While off, message blinks leave the backlight dark. Every role; reachable from remote CLI. |
| `set bl.brightness <1-100>` | default **100** | *(ZephCore only, boards with a PWM backlight: `disp_backlight_pwm` in the devicetree, ThinkNode M8)* Backlight brightness while lit, in percent (`40` or `40%`), applied live and persisted (`bl_bright`); 50 on a watch (`CONFIG_ZEPHCORE_UI_BACKLIGHT_DEFAULT_PCT`). Depends only on the PWM backlight; a watch's CLOCK page Brightness sets the same value. On these boards a press on the BACKLIGHT page steps off -> 10 -> 20 ... 100 % -> off (on a watch, the CLOCK page's Brightness). |
| `nightmode [on\|off]` | default **off** | *(ZephCore only, a companion with a buzzer or a separate backlight, listed in the companion's `help ui` with `night.start` / `night.end`)* Night mode: from `night.start` to `night.end` a backlight lights at `bl.night` (a backlight without PWM as by day), and the message blink, the charge light, the radio activity flash (`leds`, an LED or the M8 frontlight) and the buzzer stay off; vibration and `findme` still work. Bare `nightmode` replies with the window, `> on, 23:00-08:00` / `> off, 23:00-08:00`; so do `nightmode on` / `nightmode off`, `OK - nightmode on, 23:00-08:00`. On a watch the CLOCK page's Оповещения → Ночной режим toggles it (23:00..8:00 when there is no window yet). Companion only: the repeater and the room server have no night mode (until 2026-12-28 they had it with a backlight); reachable from remote CLI. Persisted (`night`). |
| `set bl.night <1-100>` | default **10** | *(ZephCore only, a companion with a PWM backlight: `disp_backlight_pwm`, ThinkNode M8)* Backlight brightness at night (`nightmode`), in percent (`5` or `5%`), applied live and persisted (`bl_night`). The CLOCK page's Подсветка → Яркость ночью steps 5 -> 10 -> 20 -> 30 -> 50 -> 5 %. |
| `set night.start <H:MM>` / `set night.end <H:MM>` | default **23:00** / **8:00** | *(ZephCore only, a companion with a buzzer or a separate backlight; until 2026-12-28 `bl.night_start` / `bl.night_end`)* The night of `nightmode`, local time (`tz.offset`), `H:MM` or `HH:MM` (`23:30`, `7:00`). It may stay within a day (`1:00`..`5:00`); start equal to end is no night, and so is a node whose clock is not set yet. Checked on every clock push (5 s). On a watch the CLOCK page's Оповещения → Ночь с / Ночь до step `night.start` / `night.end` by 30 min (23:00 / 8:00 when there is no night yet), shown as `11:00 PM` with `clock.format 12`. Persisted (`night_start`, `night_end`). |
| `set bl.charge fade\|on\|off` | default **fade** | *(ZephCore only, every role on boards with the charge light: `CONFIG_ZEPHCORE_UI_CHARGE_BREATH`, on by default with a PWM backlight and no LED; ThinkNode M8)* What the backlight does on external power with the display off: `fade` breathes, `on` stays lit, `off` stays dark; never while the backlight is switched off or at night (`nightmode`). Case-insensitive. The CLOCK page's Charge and the light key (with the display off, on external power) step the same setting. Applied live and persisted (`chg_light`). |
| `bl.wrist [on\|off]` / `bl.tap [on\|off]` | default **off** / **off** | *(ZephCore only, a watch with an accelerometer — ThinkNode M8; `bl.tap` needs an SC7A20 for its 400 Hz)* Light the clock face — only while the face is up and the display is off, as a key press does — on a wrist raise (the face turns from vertical to within 45° of horizontal inside 0.8 s and stays 0.2 s; once per raise) / on a double tap (a knock of 1.5 g, a second of 0.75 g 80–450 ms later, no jump of 0.75 g 0.4 s before and no knock 0.35 s after, the face up within 60° at the first, found in the raw samples: the chip runs at 400 Hz while it is on). Both run the accelerometer only while the clock face is up (it sleeps otherwise, unless `fall` needs it); they obey the backlight setting like a key press, at `bl.night` at night (`nightmode`). The CLOCK page's Подсветка → Подъём запястья / Двойной тап toggle the same settings. Local only. Applied live and persisted (`bl_wrist`, `bl_tap`). |
| `steps [on\|off]` | default **off** | *(ZephCore only, a companion with an accelerometer — ThinkNode M8, M3, T1000-E)* Bare: whether it counts and the steps since local midnight, `> on, today 4312`. `on`/`off`: count steps; a watch (M8) shows the day's count on the clock face, at the left of the AM/PM row, and on the STEPS page. The accelerometer then runs all the time (50 Hz), not only while the face is up. The threshold floats with the signal (the middle of its recent highs and lows, as Analog Devices' pedometer), so a weak walk and a pocket count too; a walk counts once 8 regular steps came in a row. The count lives in RAM: it starts at 0 at local midnight (`tz.offset`) and after a reboot. At midnight the day's count goes to the v-contact and to the tracking group (`tracking.group`, whether tracking is on or not) as `👣 Шаги за 20.12.2026: 8342`, to the group at a random point within 5 minutes, as a repeater's `bat.stats`. A press on the STEPS page steps the same setting. In `help extra`, after `fall`; also over the remote CLI. Applied live and persisted (`steps`). |
| `voice [on\|off]` | default **on** | *(ZephCore only, companion builds with `CONFIG_ZEPHCORE_UI_VOICE`; on a watch — ThinkNode M8 — it covers `hourbeep` only, also Оповещения → Время голосом)* `on`: a single tap (two on M3-MAMA) says the time and the tracking, sound, LED and GPS button actions are confirmed in words, plugging the charger in says the charge in percent, as does unplugging it, 3 s later, and `hourbeep` says the hour. `off`: beeps, and that tap sends an advert, as in other builds. Bare: `> on` / `> off`. Applied live, persisted; reachable from remote CLI. |
| `sunset [on\|off]` | default **on** | *(ZephCore only, every companion)* Bare: whether it is on and today's sunrise and sunset at the node's position and `tz.offset`, `> on, rise 08:58, set 15:57` (or `no position`, `clock not set`, `polar day`, `polar night`). `on`/`off`: post `🌅 Рассвет 08:58, закат в 15:57` at sunrise and `🌇 Закат 15:57` at sunset to the v-contact. Needs the clock set and a position (GPS or `set lat`/`set lon`); nothing is posted for an event already past at boot or after a clock change. Also on a screen with a buzzer: НАСТРОЙКИ → Оповещения → Рассвет/закат. In `help clock`, before `time`; also over the remote CLI. |
| `alarm <1-5> on\|off` / `alarm stop` / `set alarm.<n> <H:MM>` / `set alarm.<n>.days <repeat>` / `set alarm.<n>.melody <1-6>` / `set alarm.<n>.name [text]` | default **off**, **7:00**, **once**, **1**, **Будильник N** | *(ZephCore only, companion with a buzzer: a watch, or a board without a display with an RTC chip — ThinkNode M1, M3, M5, M8, Muzi Works R1 Neo, MeshTracker X1)* Five alarms on local time (`tz.offset`). Repeat: `once`, `daily`, `weekdays`, `weekends` or days `mo,tu,we,th,fr,sa,su`; a `once` alarm switches itself off when it rings. Tunes: 1 Super Mario, 2 Nokia Tune (Tárrega, Gran Vals), 3 Sonate (Beethoven, Moonlight Sonata, the opening bars), 4 Fur Elise (Beethoven), 5 Love&Hate (Michael Kiwanuka, Love and Hate), 6 Mnogotochie (Многоточие, Щемит в душе тоска, the chorus riff). Name: up to 32 bytes of UTF-8 (16 Cyrillic letters), e.g. `set alarm.1.name На работу`; `set alarm.1.name` with no text gives back `Будильник 1`; the watch cuts a long name to the panel. A due alarm rings its tune over and over, past `buzz off` and night mode, with the display on, the LEDs and the backlight flashing on the beat (at night and at `leds off` / `bl off` too), a vibration motor on it whatever the notification mode (a watch that has one), for 2 min; the panel shows the time and the date where the clock face has them, a bell above the time and the alarm's name, larger, under it; a press snoozes it (`clock.snooze`, 5 min by default) and one held 1.5 s stops it (ThinkNode M8: the encoder or E snoozes, the encoder held stops; M1 and M5: the upper key only); `alarm stop` stops it too. Checked on every clock push (5 s); a clock that jumps more than 10 min rings nothing in between. The CLOCK page's Будильники → Будильник 1..5 step the same settings (the name on the first row, read-only; Включён, Часы +1 (`7 AM` with `clock.format 12`), Минуты +5, Повтор once → daily → weekdays → weekends, Мелодия with a preview). Local only. Persisted (`alarm_on`, `alarmN_min`, `alarmN_days`, `alarmN_tune`, `alarmN_name`). |
| `vibro [1-3]` | default **1** | *(ZephCore only, a companion with a vibration motor: MeshTracker X1, LilyGo T-Impulse Plus; in `help ui`)* Vibration strength: `1` weak (25 % of the full drive), `2` medium (60 %), `3` full. Bare shows it as `> 1`. Saved, applied live; typed at the node or in the app it plays a one-second sample, over LoRa it does not. `buzz` still decides whether the motor runs |
| `hourbeep [on\|off]` | default **off** | *(ZephCore only, as `alarm`: ThinkNode M1, M3, M5, M8, Muzi Works R1 Neo, MeshTracker X1; and T1000-E, without the alarms and in `help clock`: no RTC chip, so silent after a reboot until the clock is set)* A short chime (two high beeps; the hour in words with `voice on`) at the top of every local hour (`tz.offset`), checked on the same clock push as the alarms; not past `buzz off` or night mode; a vibration motor clicks twice with it when the notification mode has vibration on. A clock that jumps more than 10 min chimes nothing. The CLOCK page's Оповещения → Каждый час steps the same setting. In `help clock` (until 2026-12-28 `help alarm`), and reachable from remote CLI. Persisted (`chime`). |
| `set clock.format 12\|24` | default **24** | *(ZephCore only, the companion of a watch board: `CONFIG_ZEPHCORE_WATCH`, ThinkNode M1, M5, M8, LilyGo T-Echo)* The clock face's time: `24` as `HH:MM`, `12` as `H:MM` (12:00 at noon and midnight) with `AM`/`PM` on the row above, flush with the digits' right. Only the face and the times on the CLOCK page (the alarms `7:30 AM`, Часы `7 AM`, Ночь с / Ночь до `11:00 PM`); the top bar and the other pages keep 24 hours. The CLOCK page's Часы → Формат времени steps the same setting. Applied live and persisted (`clock_12h`). |
| `set date.format dd.mm.yyyy\|yyyy-mm-dd` | default **dd.mm.yyyy** | *(ZephCore only, the companion of a watch board: `CONFIG_ZEPHCORE_WATCH`, ThinkNode M1, M5, M8, LilyGo T-Echo)* The clock face's date, `DD.MM.YYYY` or `YYYY-MM-DD`; case-insensitive. The CLOCK page's Часы → Вид даты steps the same setting. Listed right after `clock.format` in the help. Applied live (a face that is up redraws) and persisted (`date_iso`). |
| `set clock.snooze <5-60>` | default **5** | *(ZephCore only, boards with the alarm clocks: ThinkNode M1, M3, M5, M8, Muzi Works R1 Neo, MeshTracker X1)* Minutes until a snoozed alarm rings again, any whole number. A watch's CLOCK page Часы → Повтор будильника steps the same setting by 5 min (5 ... 60, then 5). Also remote. Applies from the next snooze and persists (`snooze` in `prefs.json`). |
| `set clock.timeout off\|<5-300>` | default **off** | *(ZephCore only, the companion of a watch board: `CONFIG_ZEPHCORE_WATCH`, ThinkNode M1, M5, M8, LilyGo T-Echo)* Seconds without a key press before the display shows the clock face (time, date, battery, the state icons; see `docs/ARCHITECTURE.md`). The face is redrawn when the minute changes, on e-paper with the display off and without the backlight; a press with the display off only lights it, the next one (while lit) takes the face down. The CLOCK page's Часы → Отображать через steps the same setting (5, 10, 15, 20, 30, 45, 60, 120, 300 s). Applied live and persisted (`clock_to` in `prefs.json`). |
| `set tz.offset <-12..14>` | default **5** | Offset from UTC in hours, applied when formatting the **on-device clock display** — the top bar, the status page (companion and server roles) and the joystick System -> Time screen, which show e.g. `GMT+2`, `GMT-3:30` or `GMT+5:45` instead of `UTC` (`GMT+1245` for the two-digit-hour zones +10:30 and +12:45/+13:45, to fit 8 characters). Decimal hours in quarter-hour steps, as upstream MeshCore 1.18+ (`5.5` = +5:30, `5.75` = +5:45, `-9.5` = -9:30); any other fraction is refused (`Error: offset must be whole quarter hours`), where upstream stores it as given. The reply and `get tz.offset` print the stored value exactly (`OK - tz.offset=5.75`; upstream prints one decimal, so `5.8`). Accepts `default`. **Display only, by design.** The RTC itself, `clock`, `clock sync` and `time <epoch>` all stay UTC: they round-trip with each other, apps parse them, and an offset that reached the clock would read as a jump to every timestamp consumer on the node (advert timestamps, the ACL's monotonic `sender_timestamp` gate, MeshTimeSync) — a backward clock silently mutes a node on the mesh. Accepted on headless nodes, where it is simply inert. |
| `set adc.multiplier <mult>` | `0` (use board default) or 100–30000 | Battery voltage ADC calibration multiplier, set directly. Rejects non-numeric input, NaN/inf and negatives. |
| `set adc.multiplier target <mv>` | 3000–4400 mV | *(ZephCore only)* Calibrate against a voltage you measured with a multimeter: rescales the current multiplier so the ADC reads `<mv>`. Replies with the old and new multiplier plus the before/after reading. `Error: no ADC reading on this board` if the board has no battery ADC. |
| `set adc.multiplier full` | board must be fully charged | *(ZephCore only)* Same calibration, but against the board's battery-curve 100% point instead of a hand-measured value. Only meaningful on a full charge. |
| `chargewait <on\|off>` | default **off** | *(ZephCore, repeater and repeater bridge)* Wait for charge. On the third reading in a row (30 s apart) under `chargewait.threshold`, on battery only, the repeater stops forwarding (`repeat off`), turns the GPS off (if fitted), the LEDs off (the charge indication on USB still shows) and the buzzer off (if fitted) and turns `meshtimesync` on. On the third reading in a row at the threshold's charge plus 5 percentage points (battery curve of the board, capped at 100 %), on battery or a charger, all five go back to what they were before the wait. What was on is stored in `prefs.json`, so a reboot during the wait keeps waiting and still restores it. During the wait the five settings cannot be changed: `set repeat`, `leds on\|off`, `gps on\|off\|once`, `gps period <t>` and `meshtimesync on\|off` reply `Error: chargewait active` (USB and remote), and the LED and GPS button/switch actions are ignored. `chargewait off` during the wait restores everything at once. On entry the repeater posts `<name>: Ожидание заряда!` and on exit (by charge or by `chargewait off`) `<name>: Заряд восстановлен!` to `alerts.group`, each with the charge, voltage, temperature and uptime, like the auto-shutdown notice, the exit one then `💤 <duration>`, how long the wait lasted (from the RTC time stored at entry, so a reboot in between counts; left out when the clock was not set at entry), and the states after the change, one per line: `🗣️ ON|OFF` (repeat), `💡 ON|OFF` (LEDs) and, on a board with GPS, `🛰️ ON|OFF`. Built where `autoshutdown` is (`CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS` above 0: nRF52 by default). Also from the remote CLI (`help bat`). |
| `set chargewait.threshold <mV>` | 2800–4200 (from the board's floor, 3200 with the LiPo profile), default **3400**, **3600** on ThinkNode M6 (a board sets it with `CONFIG_ZEPHCORE_CHARGE_WAIT_DEFAULT_MILLIVOLTS`) | *(repeater)* Wait-for-charge threshold. Applies from the next reading. |
| `autoshutdown <on\|off>` | | *(ZephCore only)* Low-battery power-off on the companion **and the server roles**, at `autoshutdown.threshold`. Below it the node powers off to protect the cell, on the third low reading in a row (30 s apart) and never while externally powered. On the server roles it also runs from the remote CLI (`help bat`). Only on builds with `CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS` above 0, which is the default: 3200 on nRF52 and on the Raspberry Pi Pico W (set in its board.conf; it has no USB detect, so a USB-powered Pico is not exempt), 3250 on the ThinkNode M5 and 3300 on the Heltec V3 and V4 (no USB detect either: a V3/V4 on USB with a flat or missing cell powers off; `autoshutdown off` there), 0 elsewhere, where both `autoshutdown` commands are absent. A companion with an app connected announces the power-off first. The server roles start with it **off** (on at 2800 mV on the XIAO nRF52840: a board sets this with `CONFIG_ZEPHCORE_SERVER_AUTO_SHUTDOWN_MILLIVOLTS`); the threshold starts at 2800 mV there (the companion starts with the board default) and, when it fires, post `Отключение!` with the charge, voltage, temperature and uptime to `alerts.group`, power off once it is on the air, and store the reason for `get pwrmgt.bootreason` on the next boot. |
| `autoshutdown.alert [on\|off]` | default **on** | *(ZephCore only, companion)* Whether auto-shutdown first posts `Отключение!` with battery, uptime and GPS lines to `alerts.group` (default `#zephcore`). Off: no message, the power-off itself is unchanged. Bare, it shows the state and the group: `autoshutdown.alert: on, group #zephcore (public)`. Kept in `prefs.json` (`zc.aoff_em`). Was `get/set autoshutdown.emergency`. Remote contacts may read it only. Listed in `help alerts`. |
| `shutdown.alert [on\|off]` | default **on** | *(ZephCore only, server roles)* Whether auto-shutdown first posts `Отключение!` to `alerts.group`. Off: the node powers off at once, without the notice, and still stores the reason for `get pwrmgt.bootreason`. Bare, it shows the state. Kept in `prefs.json` (`zc.aoff_em`, the pref the companion's `autoshutdown.alert` uses). USB and remote CLI (`help alerts`); only on builds with `autoshutdown`. |
| `set autoshutdown.threshold <mV>` | companion 2800–4200 (3000–4200 on the MeshTracker X1, 3200–4200 with the LiPo profile), server roles **2500–4200**; default **3200** on the companion (the board's; **3300** with the LiPo profile), **2800** on the server roles (**3200** with the LiPo profile) | *(ZephCore only)* On the companion the lowest value is the board's floor, `CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MIN_MILLIVOLTS` (2800; **3200** with the LiPo profile, `CONFIG_ZEPHCORE_BATTERY_LIPO`: ThinkNode M1, M3, M8, T1000-E, LilyGo T-Echo; it is also the server-role default there). On the server roles it is 2500 mV whatever the cell profile (`AUTO_SHUTDOWN_FLOOR_MV`); `chargewait.threshold` keeps the board's floor. A cutoff saved below the floor rises to it at boot and stays on. The cutoff `autoshutdown on` uses; while on it applies at once. A node saved with auto-shutdown on keeps its cutoff as the threshold. Also `get autoshutdown.threshold`; the companion allows only the `get` remotely. |
| `meshtimesync [on\|off]` | default **on** without GPS (no GNSS receiver in the devicetree, or `no_gps`), **off** with GPS | *(ZephCore only)* Mesh time sync: automatically correct this node's clock from the consensus of Ed25519-signed advert timestamps heard on the mesh. Steps at most ±1 h per step, one step per 6 h; abstains without a quorum (default 6) of tenured agreeing senders; never overrides a clock set in the last 7 days, whether from GPS (re-armed on every fix) or a manual set. See `MESHTIMESYNC.md`. |
| `set cad.auto <on\|off>` | default **on** | *(ZephCore only)* Adaptive CAD: let the staircase controller move the operating detPeak offset based on probe statistics. On by default (repeaters and companions); at the default 15 s probe interval it responds to environment change in ~1–2 h. Turn off to observe/hand-tune via `get cad.stats` + `set cad.offset`. See `ADAPTIVE_CAD.md`. |
| `set cad.offset <n>` | −8 to 12, default 0 | *(ZephCore only)* Operating detPeak offset from the chip family's base for the current SF, bandwidth and CAD symbol count (Semtech LoRa Basics Modem reference tables; SX126x ~18–34, LR11xx ~50–85, LR20xx its own symbol-indexed table). Negative = more sensitive LBT (catches weaker signals, risks false busy), positive = less sensitive. Wide range so dense hilltops / quiet valleys can settle far from base. The per-family absolute clamp in the driver (SX126x 12–48, LR11xx 40–100, LR20xx 48–90) is a firmware guardrail against a CAD that never/always fires, not a chip limit (`cadDetPeak` is a full `uint8_t`); the driver reports it so the controller narrows this range to match rather than exploring offsets that collapse onto one peak. Applied live; the auto staircase may move it later if `cad.auto` is on. |
| `set probe.interval <sec>` | 0 (off) or 10–255, default **15** | *(ZephCore only)* Seconds between periodic radio measurements. ONE reading serves both: the noise-floor RSSI sample (median of 8) and the CAD calibration probe, which consumes that same reading rather than measuring separately — so this is also the noise-floor sampling rate, and it sets how often an idle repeater wakes. Default 15 s → ~1–2 h CAD staircase response; the floor EMA warms up over 8 samples (~2 min) and its unguarded bypass runs every 16th (~4 min). Longer = fewer wakes, slower to track a changing RF environment. 0 disables CAD probing entirely (also freezes auto adaptation); the floor sampler then falls back to its build-time default. |
| `set cad.busycap <pct>` | 0 (off) or 10–90, default **15** | *(ZephCore only)* Faint-tolerance / airtime cap: the max percentage of **quiet-moment probes** that may trip on a faint signal before the staircase backs off to a less sensitive detPeak. Not a percentage of TX attempts — probes are prefiltered to quiet moments, so strong traffic never enters the statistic. On a congested hilltop most busy verdicts are distant traffic won on capture anyway, so deferring for all of it starves the node's own airtime. Self-targeting: a quiet node's busy rate never reaches the cap. Shown as `bc:` in `get cad.stats`. 0 disables the cap (pure knee-seeking). |
| `set cad.ceiling <sec>` | 5-59, default **15** | *(ZephCore only)* Listen-before-talk escape hatch. A packet still held back this many seconds after the channel check first found the channel busy is sent without the check. A packet being received at that moment still holds it back, for at most that packet. The duty-cycle limit still applies. Applies at once. Counted as `ceil` in `get lbt.stats`. |
| `set cad.reset` | | *(ZephCore only)* Full CAD reset: clears the accumulated per-level probe statistics **and** returns the operating detPeak offset to the family base (`cad.offset` = 0), applying it to the radio live and persisting it. Use after a change to the base tables, or to undo a staircase that has walked somewhere unhelpful. Before 1.17.4 this cleared only the statistics, leaving the node to re-converge *from* the walked offset with no evidence for why it was there. `set radio`, `set freq` and the companion app's set-radio-params now run this automatically when they move freq, bandwidth or SF, so it is only needed by hand after a firmware base-table change. |
| `set extra.sf <sf> [sf] [sf]` | up to 3 SFs, `0`/`off` clears | **LR2021 only** (`Error: unsupported` elsewhere) — LoRa *side detectors*: demodulate up to three extra spreading factors concurrently with `sf`, on the same bandwidth, so one repeater can serve several SF communities. Which SF a packet arrived on is a chip-side readout, not a guess. Chip constraints, enforced in the driver and reported as `Error: unsupported or invalid extra SF config`: every extra SF must be **greater** than `sf`, all distinct, highest−lowest ≤ 4, and at BW ≥ 500 kHz at most 2 (only 1 when `sf` ≥ 10). **Receive only, and the bridge it creates is one-way.** TX always uses the single configured `sf`, and all detectors share one bandwidth, so this is multi-SF, not multi-channel. A node with `sf 7` + `extra.sf 8` hears SF8 traffic and *does* forward it — but the forward goes out at SF7, so traffic moves SF8 -> SF7 only and nothing comes back. An SF8 node's direct messages are delivered while its ACKs never arrive, so it retries to its limit every time; adverts and one-way flood traffic propagate fine. Because every extra SF must be **greater** than `sf`, the main SF is always the lowest in the set and TX always uses it — so the bridge direction is fixed at high-SF-in / low-SF-out and **cannot be reversed**. Two nodes back to back both point the same way; there is no configuration that carries SF7 -> SF8. Treat it as a collector for slower-SF stragglers, not as a link between two SF islands. Applied live and restored on every RX entry. **Interaction with CAD:** the chip's SF constraint for CAD is the inverse of the one for RX, so the driver switches side detectors off for each LBT CAD and back on when RX re-arms — two extra SPI commands per TX, no configuration required. Persisted; a set that no longer fits after an `sf`/`bw` change is refused at boot and logged. |
| `set prv.key <hex>` | **128-char hex** (64-byte expanded Ed25519 key) | Replace private key; derive new identity *(reboot to apply)*. The length must be exact — `fromHex` rejects anything else with `Error, bad key`. `get prv.key` returns the same 128-char form. Not USB-gated. |

> **2.4 GHz and the wide bandwidths — LR2021 only.** The LR2021 has a second RF path covering 1.9–2.5 GHz, and the driver picks the band automatically from the frequency: at or above **1500 MHz** it selects the high-band power amplifier, the high-band receive path and high-band front-end calibration (the same split Semtech's own reference BSP uses). Below that nothing changes.
>
> Transmit power is clamped to the active band's ceiling — **+22 dBm sub-GHz, +12 dBm on 2.4 GHz** — so a node carrying `set tx 22` into the 2.4 GHz band transmits at 12 while `get tx` still reports what you asked for.
>
> Bandwidths above 500 kHz (**203, 406, 812, 1000 kHz**, accepted as either the round number or the exact one) are the ordinary 2.4 GHz LoRa steps and exist only on this chip. The CLI refuses them on every other radio, because those drivers silently fall back to 125 kHz for a bandwidth they do not implement — which would put the node on a channel width it never reported.
>
> **Both ends must be on the same band.** This is a separate network, not a bridge to sub-GHz, and range is far shorter at equal power. On a board with two antenna ports (the LR2021 LoRa Plus EVK) the 2.4 GHz signal leaves the **HF** socket, so that antenna has to be connected.

---

## Notes

- **LED topology differs by board, and it changes what `leds.radio` / `leds.hb` can do.** DT aliases
  decide it: `lora-tx-led` or `lora-tx-pwm-led` drives the radio activity LED, and `led0` (falling back
  to `led1`) drives the heartbeat. Of the 35 boards in tree:
  - **Separate pins (6)** — `rak4631`, `sensecap_solar`, `thinknode_m1`, `thinknode_m6`, `lilygo_techo`,
    `xiao_nrf52840`. Both settings are fully independent. `xiao_nrf52840` has three LEDs, used as on `thinknode_m3`:
    green heartbeat, red low battery and charge level, blue radio. `thinknode_m6` uses its one red LED for the
    heartbeat, low battery and the charge level on USB.
  - **One shared pin (8)** — `heltec_t114`, `heltec_t096`, `heltec_wireless_tracker_v2`, `ttgo_tbeam`,
    `gat562_30s`, `rak3401_1watt`, `rak_wismesh_tag`, `lilygo_timpulse_plus`. Here `lora-tx-led` **is** the
    heartbeat pin, so both settings drive one LED. Radio activity takes priority and the heartbeat yields
    while the radio holds the pin, so a transmit is never blanked mid-packet by the heartbeat's off-timer
    (and vice versa). Use `set leds.hb off` for an unambiguous radio indicator. `heltec_t096` and
    `heltec_wireless_tracker_v2` also alias the same LED to `heartbeat-pwm-led`/`lora-tx-pwm-led`, so it is
    dimmable with `leds.brightness`.
  - **One shared PWM-only pin (1)**: `heltec_wifi_lora32_v43` has no plain `lora-tx-led`, only
    `lora-tx-pwm-led` aliased to the same PWM LED as the heartbeat: a radio LED that exists only through
    the PWM path, dimmable with `leds.brightness` like the boards above. On ESP32, a board in either PWM
    category must not configure that pin as plain GPIO in `main()`, or the GPIO matrix takes the pin back
    from the LEDC peripheral and the PWM output goes dark; `src/server_main_common.cpp` and
    `app/main_observer.cpp` skip it automatically (`CONFIG_ZEPHCORE_LED_PWM`) whenever a PWM LED alias
    is present.
  - **No radio LED (19)**: including `wio_tracker_l1`, `t1000_e`, `meshtracker_x1`, Heltec V3/V4 and
    both ProMicros. `set leds.radio` is accepted and stored (so the setting survives onto a board that does
    have the LED) but does nothing; the reply says `(no radio LED on this board)`.
  - **No heartbeat LED (1)** — `lilygo_t3s3` has `lora-tx-led` but neither `led0` nor `led1`, so `set leds.hb`
    is stored and inert, and says so.
- **`unread` needs two things the board may not have.** The second LED lights only where `led0` **and** `led1`
  both exist **and** the build is not a repeater; elsewhere unread indication degrades to the heartbeat pulse
  widening from 20 ms to 200 ms on the single LED. More importantly the unread count comes from the
  **button UI only** — the joystick UI and every repeater/observer report 0 permanently. On those,
  `leds.hb all` behaves identically to `hb`, and `leds.hb unread` leaves the LED **dark forever**.
- **`leds off` still wins.** Both `leds.radio` and `leds.hb` sit below the master switch; with `leds off`
  the node stays dark whatever they say, shutdown flash included. All three are applied live and persisted.
  For a node that is dark in use but still blinks three times at power-off (buzzer muted), use
  `leds on` with `set leds.hb off` (and `set leds.radio off` where the board has a radio LED).
- **USB-only commands** — `get acl`, `get prv.key`, `set freq`, `log` (dump), `stats-packets`, `stats-radio`, `stats-core`, `erase` — are blocked when the command arrives over the mesh (remote admin). These are the only ones gated on `sender_timestamp == 0`; `get public.key` and `set prv.key` are **not** among them.
- **Adaptive contention window** — `txdelay`, `rxdelay`, and `direct.txdelay` are accepted and stored for Arduino prefs compatibility but have no effect. Use `get txdelay` to see the contention estimate and the current slot window. `get/set backoff.multiplier` were removed in 1.18.3 together with the per-copy delay they tuned.
- **Region load mode** — after `region load`, every line received is parsed as a region entry until a blank line is sent. The loaded map is only committed to the live region tree at that point; use `region save` to persist it. Region rows must be indented by at least one space, so an **unindented line that starts with a name character aborts the mode and is executed as a normal command** — the escape hatch if a `region load` is started by accident or a client dies mid-transfer. An abort discards the partial map, leaving the live region tree untouched. The exported wildcard header line `*` stays unindented and is ignored as before, so pasting the output of `region` still loads cleanly.
- **Reboot delay** — `start dfu`, `start ota` (nRF52 BLE-DFU path only), `reboot`, `poweroff` and `erase` defer the reset by **2 seconds** so the reply can be transmitted over LoRa first. On a companion the handler then keeps deferring in 20 ms steps until the BLE/USB transport has drained, up to a further 3 s grace. On ESP32 `start ota` starts the WiFi OTA server or opens the BLE OTA window and does **not** reboot; the reboot comes from the upload client.
