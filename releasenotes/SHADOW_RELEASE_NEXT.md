# ZephCore 1.18.3-zephcore

Tracking decides movement by distance alone, a standstill still reports, and the deferred buffer
keeps two hours of points.

> [!NOTE]
> A normal upgrade keeps your identity, settings, contacts and phone pairing.

> [!NOTE]
> The private group flow — keys, `tracking join` slips and the confirm reboot —
> is verified on hardware (2026-11-29).

---



## Step counter: ThinkNode M8, M3, T1000-E

A companion with an accelerometer counts steps: ThinkNode M8, M3 and T1000-E, from the CLI (`steps [on|off]`)
and with the midnight report on all three; the M8 also on its screens. A new ШАГИ page, before СЕКУНДОМЕР, shows the day's steps
large in the middle (`99 000`, the word `шагов` under it) and turns the counter on or off with a press; the CLI has `steps [on|off]` (off by default;
bare `steps` gives the state and the day's count, `> on, today 4312`). While it counts, the face shows footprints
and the steps since local midnight above the time at the left, on the AM/PM and bell row. The threshold floats
with the signal, as in Analog Devices' pedometer, behind a 2.5 Hz filter, so a weak walk and a pocket count
while shaking does not; a walk counts once eight regular steps came in a row, so hand movements stay out; the count lives in RAM and starts
again at midnight and after a reboot. At midnight the day's count (`👣 Шаги за 20.12.2026: 8342`) comes to
the v-contact at once and goes to the tracking group, whether tracking runs or not, at a random point within
5 minutes, as a repeater's battery statistics do, so watches do not transmit together. While it is on the accelerometer runs all the time, which costs some
battery. With the step counter, fall detection and the gesture lights off, the accelerometer sleeps, now also
right after a reboot. Built for M8, M1, M3, M5 and T1000-E; not yet checked on the wrist or in a pocket.

## Sunrise and sunset notices

Every companion posts `🌅 Рассвет 08:58, закат в 15:57` at sunrise and `🌇 Закат 15:57` at sunset to the
v-contact, from the node's position and `tz.offset`, once the clock is set. On by default; `sunset [on|off]` in the
CLI (also remotely), and НАСТРОЙКИ → Оповещения → Рассвет/закат on a screen with a buzzer. Bare `sunset` shows today's
times. A boot or a clock change never reports a sunrise or sunset already past; polar day and night report
nothing. Not yet checked on hardware.

## A sound for every on/off toggle in the settings

On a screen with a buzzer, every on/off toggle in НАСТРОЙКИ confirms with a sound, Падение, Поворот and Энкодер
now too, and so do the BLUETOOTH, WIFI (to the end, before its restart) and bridge pages. The settings (Каждый
час too), the alarms, the STEPS, BLUETOOTH, WIFI and bridge pages and the backlight play only the ending: a high note for on, a
low one for off. The counted beeps (two for tracking, three for sound, four for LEDs, five for GPS, six for Geo,
seven for OFFGRID) stay with the button actions they tell apart.

## CLI: on/off settings as short commands, help order

These on/off settings are now short commands without `get`/`set`: bare shows the state, `on|off` switches it.
- `meshtimesync [on|off]` on every role (repeater, room server, bridge, companion, observer); bare still shows the
  dry-run, `default` still works on the CommonCLI roles.
- `leds [on|off]`, `display.rotate [on|off]`, `input.rotate [on|off]` on every role.
- `bl.wrist [on|off]`, `bl.tap [on|off]` (M8), `hourbeep [on|off]` (watches and boards with a buzzer and RTC).
- `gps diag on|off` arms the module-configuration report; bare `gps diag` stays MeshCore's diagnostics, and
  `get gps diag` reads the report. On a repeater it is in `help gps.diag`, the last line of `help gps`.

The old `get/set` forms reply `Error: use <name> [on|off]`. Help groups list commands first, then `get/set` alphabetically: `help mesh`, `help extra`
(`fall [on|off]`, `findme`, `offgrid [on|off]`, `steps [on|off]`); `help rf` and `rf.adv` are alphabetical;
`help id` starts with `get public.key`; `sunset [on|off]` is in `help clock`, `steps [on|off]` in `help extra`.

## No restart notice at boot

The companion no longer posts `Перезагрузка: <cause>` to the v-contact after every start. The cause stays in
the boot log and in `get pwrmgt.bootreason`; `Прошлое выключение: низкий заряд` after a low-battery shutdown
still comes.

## A bell on the watch face while an alarm is on

A watch with a buzzer, and so with alarms (ThinkNode M8 among them), shows a filled bell on the clock face while at least
one alarm is on: above the time on the right, a little taller than AM/PM and just before it (in the 24-hour format,
where AM/PM would be).
## ThinkNode M1 and M5 are watches

The M1 and the M5 keep their time in their battery-backed RTC, and now have the M8's watch features: the clock face after
`clock.timeout`, the НАСТРОЙКИ page (Часы, Будильники, Подсветка, Экран, Оповещения), the five alarms, the
hourly chime, the СЕКУНДОМЕР and ТАЙМЕР pages, sunrise and sunset on the face. Without an encoder the menus
work as the chats do: a press steps to the next row, a double press goes back, a hold opens or changes the
row; on the stopwatch a press starts or pauses and a hold resets. A ringing alarm snoozes on a press and
stops on a 1.5 s hold. Only the companion is a watch: the M1 and M8 repeaters keep the plain pages
and lose `clock.timeout` (new board flag `CONFIG_ZEPHCORE_WATCH`).

The clock face can be turned off, and is off by default: НАСТРОЙКИ → Часы → Отображать через steps ВЫКЛ → 5 s →
… → 300 s → ВЫКЛ, and `set clock.timeout off` (or `0`) does the same; `get clock.timeout` answers `off`. A watch
that saved a delay keeps it. While the face is off a watch shows the СООБЩЕНИЯ page again.

The LilyGo T-Echo companion is a watch too (its PCF8563 keeps the time): the clock face, the НАСТРОЙКИ page and
the СЕКУНДОМЕР page (a backlight flash each minute, no beep), without the alarms, chime and timer, as it has no
buzzer. On its one button a hold enters and changes, a tap steps to the next row and a double tap goes back; on
the stopwatch a hold starts or pauses and a double tap resets.

## ThinkNode M5: WiFi companion

The M5 companion now carries the WiFi companion transport beside BLE and USB (`help wifi`: `set wifi.ssid`,
`set wifi.pwd`, `set wifi.enabled 1`), as the Heltec V3 and V4 do. DRAM is at 97.8 % with it.

## One-button chats: entered like the menu

On a one-button board (LilyGo T-Echo) the ЧАТЫ list is now entered as the НАСТРОЙКИ menu is: a hold enters the
list (Public highlighted), and then opens the highlighted chat, its quick replies and sends one; inside, a tap
steps the chats, the chat's pages or the reply rows, and a double tap goes one level up. Until the list is
entered a double tap flips back a page instead of walking the list.

The NAV page is entered the same way ("Держи - открыть"): inside, a tap steps the points, a double tap leaves,
a hold runs GO!/STOP and a 5 s hold saves the point.
The СЕКУНДОМЕР page on the T-Echo too: a hold enters it, then a tap starts or pauses, a hold resets and a double
tap leaves. No page takes the double tap any more before it is entered.

## Larger text on the action pages

On mono screens the centred rows of the BLE, ADVERT, OFFGRID, DFU, BLE OTA and Выключение pages are drawn larger:
the 6x8 font magnified as far as the row fits the width (up to 3x), where that beats the page font.

## OFFGRID page: beep and place

Switching OFFGRID on or off from its page now beeps on a board with a buzzer, as the LEDS and sound toggles
do: seven beeps, then a rising (on) or falling (off) tone, for the mode the radio ended up in. The page now
stands before BLE. On the GEO page the large coordinates sit closer to the rows above and below them.

## Alarms and the hourly chime without a screen

Companions without a display that have a buzzer and an RTC chip — ThinkNode M3, M6, Muzi Works R1 Neo,
MeshTracker X1 — get the watch's five alarms and the hourly chime, set from the CLI or the app: `alarm`,
`set alarm.<n> 7:30`, `set alarm.<n>.days`, `set alarm.<n>.melody`, `set hourbeep on`. A ringing alarm plays its tune
for up to 2 minutes, past the mute and night mode (the MeshTracker X1 vibrates too); a press snoozes it 5
minutes, a 1.5 s hold stops it, and that press does nothing else (no SOS, no advert). While an alarm rings, the
GPS switch and the charger inputs now pass to the node, on every board.

## CLI: `alarm.<n>.melody`, the clock group, tracking before nav

`set alarm.<n>.tune` is now `set alarm.<n>.melody` (the list line reads `melody 1`); the saved alarms keep their
melody. The app's help always has a `clock` group: `tz`, `clock sync`, `time <epoch>` and `get/set tz.offset`
moved there from `help sys` (they work as before), and a watch adds its face settings. The group list names
`tracking` before `nav`.

## Repeater help lists `shutdown`

The repeater's and the bridge's help (USB and remote) list `shutdown` instead of `shutdown y`: on the server roles
`shutdown` powers off at once, with no confirmation, as it always did. The companion still asks for `shutdown y`.

## ThinkNode M5: BLE OTA works

`start ota` on the M5 companion answered `Err: no OTA in this build`: the board turned the GATT Service
Changed characteristic off, and the BLE OTA window registers its update service at runtime, which needs it.
Service Changed is back on, so `start ota` opens the window and nRF Connect Device Manager takes the
`-update.bin`. Built, not yet run on hardware.

## ThinkNode M8: the frontlight shows a transmit

The M8 has no LED, so nothing showed that a message went out. With `leds on` the frontlight now lights for
each transmit, as the TX LED does on other boards; `leds.radio` picks transmit, receive or both, `leds off`
turns it off. It answers to `leds` and night mode alone: it flashes with the backlight switched off, not at
night (`nightmode`), and only stays out of the way of a backlight that is lit and of a
lit charge light. The switch is CLOCK → Оповещения → Вспышка
(ВЫКЛ → TX → RX → ВКЛ), and the `leds` commands appear on the M8 with it.

## The splash says `OTA` on an image that updates over the air

An ESP32 image with BLE OTA (ThinkNode M5, Heltec V4) or WiFi OTA shows `v1.18.3 OTA` under the logo, so
you can tell before `start ota` whether the node takes a `-update.bin`. nRF52 images do not: their OTA
lives in the bootloader, not in the image.

## Heltec V3 and V4: low-battery auto-shutdown

The Heltec V3 and V4 now carry `autoshutdown` (on at 3300 mV on the companion, off on the repeater and
bridge, as everywhere). Neither board can tell USB power from the cell, so a node on USB with a flat or
missing cell turns itself off at that reading: use `autoshutdown off` on such a node.

## Help lists `start ota` and `start dfu` only where they work

The companion help (app, LoRa and USB) shows `start ota`/`stop ota` only in a build that can take an update
over the air (nRF52 bootloader, BLE or WiFi OTA), and `start dfu` only where the chip has a DFU mode to
reboot into. The Heltec V3 companion has no OTA (too little RAM), so it shows neither OTA line; the local
build then also skips its `-update.bin`.

## Companions without GPS build again

The `sos.*` and `alerts.*` group commands sat inside the GPS-only block, so every companion built without
GPS (`nogps`, the Heltec V3 in particular) failed to compile.

## `start ota` and `start dfu` play their tune

The bootloader entry tunes (OTA a high quick rise, DFU the same rise an octave lower) played only when the update was started from the screen
or a key; `start ota` and `start dfu` from USB, the app or LoRa were silent. The tune now belongs to the reboot
into the bootloader itself, so every way in plays it, once.

## SOS and alerts groups on the companion, a slip after every join

SOS (with the fall alarm) and the auto-shutdown message no longer go to the fixed `#sos` and `#zephcore`: each
has its group, set like the tracking group. `sos.group`, `sos.private`, `sos.group.key`, `sos join [<slip>|y]`
(default `#sos`) and `alerts.group`, `alerts.private`, `alerts.group.key`, `alerts join [<slip>|y]` (default
`#zephcore`, the repeaters' names). `set <group>.private 1` makes a group private with its own key and sends the
slip to vContact; `<group> join y` switches, restarts and then hands the new group's slip to vContact (never to
the group) to pass on — `tracking join y` now does that too. New help groups `sos` and `alerts`; the remote help list lost
its `Use: help <group>` line to stay inside one LoRa reply.

## `tracking` and `autoshutdown` show their groups

Bare `tracking` now answers `tracking: on (10 min), group #tracks (public)`, and the companion's bare
`autoshutdown` adds its alert and group: `autoshutdown: on, 3200 mV, alert on, group #zephcore (public)`.

## `autoshutdown.alert [on|off]`

The companion's switch for the `Отключение!` message to `#zephcore` before a low-battery power-off is now a
short command like `autoshutdown`: `autoshutdown.alert` shows it, `autoshutdown.alert on|off` sets it
(was `get/set autoshutdown.emergency`), listed in `help alerts` beside the group it posts to. The saved value
carries over.
## Tracking follows distance, not speed

A tracking report now goes out when the position has moved **25 meters over one report interval**
(measurement to measurement; was 50, and 100 while standing). GNSS speed no longer decides
anything: within 25 m a fix is GPS drift, past it the node is walking — whatever the speed says. A
slow walk that used to be filtered out as "standstill" now reports and counts.

- A standstill is no longer silent: a `🅿️ 30м` heartbeat with the coordinates goes out every third
  report interval after the last movement — "not moving for 30 minutes, link is up" — and the number
  grows with each beat (`1ч`, `1ч30м`, …). A walk out of a standstill that never reached a
  heartbeat opens with `🅿️ 20м` — how long it sat still; after a heartbeat the walk report is as
  usual. All times use the compact form already known from summaries (`30м`, `1ч05м`,
`1д9ч15м`); zero parts drop — `1ч` and `2д`, never `1ч00м` or `2д0ч00м`.
  A heartbeat is a link-alive beacon, not a track point: it never enters the deferred backlog (a
  send that cannot go out is simply dropped and retried next tick). A lost GPS fix keeps the
  pre-gap state — standing through it stays a standstill, moving through it stays a walk — and one
  `🛰️ Связь со спутниками потеряна...` goes out per outage.
- Report lines: a walk is `🏃 12 км/ч ↗️ СВ` and the maps link; below 2 km/h the GNSS speed and
  course are noise, so the report is just `🏃` and the link. A standstill heartbeat is `🅿️ 30м` and
  the link.
- Hike summary: every measurement window books its time and distance only under its own verdict —
  a standstill books no distance, so drift in a stand stays out of the walked path. When the numbers
  crowd the frame the walking and total-time
  lines drop before the finish link ever gets cut.
- Deferred buffer: 24 points, up from 16 — about two hours of track at the 5-minute minimum report
  interval. A point no neighbour repeated still waits and goes out later as `🕓 HH:MM 📍 <link>`.

## Daily battery statistics no longer collide at midnight

With `bat.stats on`, every repeater and room server sent its `🔋 Заряд:` report to
`alerts.group` in the same second after local 00:00, so the reports collided on the air. Each node
now sends at a random moment within the first 5 minutes after midnight.

## Low-battery alert threshold follows the battery

The default `bat.alert.threshold` of repeaters and room servers is now the battery's empty voltage
(the 0% point of the board's discharge curve) plus 10%, instead of a flat 3250 mV on nRF52 and
3500 mV elsewhere: 3410 mV on the generic curve and on T1000-E, ThinkNode M1/M3/M5/M9, XIAO;
3520 mV on ThinkNode M6 and Heltec T114; 3289 mV on RAK WisMesh Tag; 3065 mV on SenseCAP Solar.
A node that already saved its battery settings keeps its threshold; `set bat.alert.threshold`
changes it.

`set bat.alert.threshold` now takes 2800 to 4200 mV. `0` no longer means "no alerts": use `bat.alert off`; a stored `0` loads as `bat.alert off`,
and a stored value outside the range moves to its nearest end.

## Room server: up to 128 posts with `room.posts`

A room server keeps the newest 32 posts, as before, and `get/set room.posts <1..128>` now changes
that, so a member who was away can get more of what they missed. Lowering it drops the oldest at
once, no reboot, over USB or LoRa. The RAM for 128 posts (about 24 KB) is reserved either way. Posts are
still kept in RAM only and lost on reboot.

## `set prv.key` works in the companion's USB CLI

The companion's USB text CLI cut every line at 127 characters, so `set prv.key` with its 128 hex
digits arrived short and answered `Error, bad key`. A line now holds 255 characters, as in the
repeater, room server and observer CLIs. Verified on hardware (2026-12-13): a full key set over USB is accepted.

## T-Echo pages turn faster

On the T-Echo a single press now turns the page 200 ms sooner: the button waits 300 ms instead of
500 ms for a second press (two presses go back a page), so a double press has to be a little quicker.

## OTA page on nRF52 boards with a screen

Every nRF52 board with a display, client or server, gets an OTA page; the menu now ends OTA, DFU, power off. It reads `BLE OTA`,
`Войти в OTA`; press twice (`Нажми подтвердить` in between), the buzzer plays a quick C-E-G rise an octave above the DFU one, and the node does what `start ota` does:
it reboots into the bootloader's BLE DFU and leaves `OTA MODE` on the screen. No USB cable needed. On
the phone, nRF Connect / nRF DFU uploads `<board>-<role>-OTA-<commit>.zip`. Joystick boards (Wio
Tracker L1 1W, GAT562) get a `BLE OTA` item in System → Device, confirmed with a second ENTER. ESP32
clients keep their BLE OTA on the DFU page.

## Repeaters update over BLE again

`start ota` works on repeaters and bridges again, over USB and over LoRa. On nRF52 it reboots
into the Adafruit bootloader's BLE DFU, and nRF Connect / nRF DFU on the phone uploads
`<board>-repeater-OTA-<commit>.zip`, which every nRF52 build now puts next to the UF2. The firmware
needs no Bluetooth for this. ESP32 repeaters built with WiFi OTA get their `start ota` / `stop ota`
back too. Not yet checked on hardware: whether the bootloader returns to the firmware by itself
when no phone connects; until then send `start ota` over LoRa with care.

## Repeaters: auto-shutdown without the notice

On repeaters, bridges and room servers `set autoshutdown.threshold` now goes down to 2500 mV
whatever the cell profile (it was 2800 mV, 3200 mV with the LiPo profile); the default stays.
The companion keeps the board's floor.

`shutdown.alert off` makes a repeater or room server power off at once on low battery,
without posting `Отключение!` to `alerts.group`; `on` (the default) keeps the notice. Bare, it
shows the state. It works over USB and over LoRa, on builds that have `autoshutdown`.

## Repeater alerts group: private, joined by a slip

`alerts.group`, where repeaters and room servers send the low-battery alert, the daily charge
statistics and the power notices, can now be a private group with its own key instead of a public
`#hashtag`, and other nodes join it with one command, as `tracking join` on a companion.

- `set alerts.private 1` makes the current group private and mints a random key (the reply shows
  it); `set alerts.private 0` returns to the public `#name`. `get/set alerts.group.key` reads or
  sets the key (32 hex chars). `get alerts.group` shows `(public)` or `(private)`.
- A bare `alerts join` prints `alerts join ZJ1…` for the current group. On another node,
  `alerts join ZJ1…` shows the name and a key mask (`0f3c…4f60`), and `alerts join y` switches the
  group at once, no reboot. Every group command, the key ones included, works over USB and over LoRa; `alerts join [<token>|y]` and the key commands are in `help access`.
- After any change of the group the node posts `alerts join ZJ1…` to the new group: copy it from
  the chat and run it on the other nodes. A node that joins posts it too, which confirms the join.
- To read a private group on the phone, add a private channel with the same name and key in the app.
- The setting lives in `battery_prefs`, now record version 5. Firmware from before this change does
  not read it and falls back to the defaults (`#repeaters`, alerts on, statistics off).

## Backlight switch in the CLI

`bl off` and `bl on` turn the display backlight off and back on from USB, the
app's CLI or remote admin — the same switch as the BACKLIGHT page. `bl off`
keeps the chosen `bl.timeout` window and `bl on` brings it back, so nothing has
to be re-entered; a bare `bl` tells whether it is on, as `leds` does. While the backlight is off, a message blink no longer lights
it. Repeaters and room servers now keep a saved `bl.timeout` across a reboot;
before, it fell back to the board default. Boards with a separate backlight only
(e-paper frontlight). The remote `help ui` of repeaters lists its settings under
one `get/set:` line to make room. On the ThinkNode M9 the keyboard UI's screen-off
setting no longer turns a switched-off backlight back on after a reboot.

## Fall detection is off by default

A fresh node, or one whose prefs are reset, starts with fall detection off;
turn it on with `fall on`. A node that already saved its choice keeps it
through the upgrade. Fall exists on the T1000-E, ThinkNode M3 and M8 only.

## Repeater auto-shutdown: off by default, with a notice

On repeaters and room servers `autoshutdown` now starts off (it was 3200 mV on nRF52); turn it
on with `autoshutdown on`, set the cutoff with `set autoshutdown.threshold <mV>` (2800 mV there by default);
`autoshutdown off` turns it off. When it fires, the node posts `Отключение!` with the charge,
voltage, temperature and uptime to `alerts.group`, like the companion's notice without a
position, and powers off as soon as it is on the air. A node that saved its choice keeps it.

## Repeaters and room servers: no companion screens

A room server with a display showed the companion's pages (messages, the group feed, SOS,
tracking, navigation); it now shows the same status pages as a repeater. The quick-reply picker
is built for companions only. SOS, tracking, `wp`, `nav` and `geo` were already companion-only in
the CLI; the button UI of a repeater or room server no longer carries them either: the SOS hold
gesture (arm and hold, one-button confirm, headless), the NAV and waypoint presses and the
tracking toggle are built for companions only. A hold on the power key of a headless repeater now
only shuts down. The message feed, the quick-reply picker and the messages, SOS, tracking, NAV and
off-grid, Bluetooth and WiFi pages, the buzzer-mode page and key, and the Doom easter egg are no longer compiled into repeaters and room servers; repeaters and room servers with a
display now have the LEDS page and, where the board has a backlight supply, the BACKLIGHT page, as on a companion (RAK4631 repeater: about
30 KB smaller).

## Repeater and room server buttons send adverts and switch the GPS

On a repeater or room server the button gestures that did nothing now work: 5 taps send a flood
advert, the GPS tap and the GPS hardware switch run `gps on` / `gps off` (saved in the prefs,
as from the CLI), and the headless single-tap gesture sends an advert. Repeaters and room servers with a display on nRF52 and ESP32-S3 also get the
DFU page (press twice to confirm), which does what `start dfu` does. The request is queued
from the UI thread and runs on the main thread.

## `leds on|off` on repeaters and room servers

Repeaters, room servers and bridges accept `leds`, `leds on` and `leds off`, the short form of
`get leds` / `set leds on|off` a companion already has. They are listed in the USB help and in
`help ui`.

## XIAO nRF52840 LEDs work as on the ThinkNode M3

On every role the green LED is the heartbeat (two pulses with unread messages) and the blue LED shows
LoRa transmits. The red LED gives three short flashes below 20 % battery and, on USB, flashes 1–3 times
for the charge level; a full cell is solid green. Before, red was the heartbeat, and the green LED showed
the charge on repeaters and unread messages on companions.

## `powersaving` only where it does something

`powersaving` is built only on ESP32 boards with light sleep. On nRF52/nRF54L boards it only stored a
setting the chip ignores (they always sleep between events), so the command and its help line are
gone there, as on every other board without light sleep. The stored setting in `prefs.json` is kept.

## No GPS lines in the USB help of a board without GPS

On a board with no GPS receiver (such as a plain XIAO nRF52840) the USB help no longer lists
`get/set gps duty`, `get/set gps standby`, `get gps diag`, the `gps` commands and the tracking settings;
those commands were never built there. The LoRa and app help already followed the hardware.

## New defaults: `multi.acks 1`, mesh time sync on without GPS, XIAO auto-shutdown, duty cycle, repeater adverts

A new node sends the extra ACK (`multi.acks 1`) on every role. A node without GPS (no receiver on the
board, or a `nogps` build) starts with `meshtimesync on`, so its clock follows the mesh; a node with GPS
keeps it off. A new XIAO nRF52840 repeater or room server powers off below 2800 mV (`autoshutdown`
on; the companion keeps 3200 mV). Every role starts with a 50% duty cycle (`af 1`, was 10%). A new
repeater sends a local advert every 180 minutes (`advert.interval 180`, was off), floods it every 24 hours
(`flood.advert.interval 24`, was 47) and forwards floods up to 32 hops (`flood.max 32`, was 64). Settings
already saved in `prefs.json` are not changed.

## Voltage and uptime on the auto-shutdown screen

The auto-shutdown screen shows the battery voltage in its title (`Батарея 3.2В` over `Выключение`) and the uptime
at the bottom centre (`Работа 6д 04ч 10м`). On e-paper
(ThinkNode M1, T-ECHO) it stays on the screen after the power-off, so you can see how long the node ran.

## `tracking join` and `shutdown y` over LoRa

On a companion with GPS, `tracking join` (with a slip, `y` to confirm, or bare to re-emit the current group's slip)
now runs from a contact with remote CLI permission too, and is listed in its remote `help tracking`.
`shutdown y` also runs remotely on a companion now and closes its remote `help sys`.

## Room server shows up as "ZephCore Room Server" on USB

A room server presented itself over USB as "ZephCore Companion" (product ID 0x0006). It is now
"ZephCore Room Server" with its own product ID, 0x0007.

## Raspberry Pi Pico W: power-off, auto-shutdown and chargewait

The Pico W can now power off: `shutdown y` and auto-shutdown put the RP2040 into DORMANT with no wake source
(power it on with RUN or by replugging the supply; it still draws a few hundred µA, unlike nRF52). With that, the
battery features are there too: `autoshutdown [on|off]` with `autoshutdown.threshold` (off by default on the
repeater and the room server) and, on the repeater, `chargewait`. The battery is read on GP26 through a 3.1:1
divider, as in MeshCore. The Pico W cannot tell USB from battery, so auto-shutdown also acts on USB power.

## BACKLIGHT page presets without PWM

The page is in Russian: `Подсветка: 5с` / `Подсветка: ВЫКЛ`, with PWM `Подсветка: 50%` and `Таймаут: 10с`; the
LEDS page reads `LEDS: ВКЛ` / `LEDS: ВЫКЛ`; the ADVERT page `Advert соседям` (the zero-hop advert) and
`(2 нажатия: Flood)`; RECENT gives ages as `12с` / `3м` / `2ч` / `1д` and `(никого не слышно)` when empty; the radio state reads
`ГОТОВ` / `ЖДЁТ` for `RDY` / `WAIT` (the rest of RADIO keeps the LoRa abbreviations); TRAFFIC is titled `Трафик`
and counts `ОШИБ:N`; BLE reads `BLE: ВЫКЛ` / `BLE: подключен` / `BLE: ожидание`; WiFi
`WiFi: ВЫКЛ`, `Сеть не задана`, `WiFi: подключение` and `Приложение: есть` / `нет`; OFFGRID `Режим OFFGRID`,
`Статус: ВКЛ`, `Включить` / `Выключить` and `Не на этой частоте`.

On a backlight without PWM (ThinkNode M1 and others) a press on the BACKLIGHT page no longer only switches between
off and the last window: it steps off, 3, 5, 10, 15, 20, 30, 60 s, off, the presets of the M8's Timeout, and
the hint names the next one (`Нажми для 10с`). A window set with `bl.timeout` goes to the next preset above it.

## GO! on the NAV page says why it did not start

A GO! that could not start the navigation used to do nothing at all. The NAV page now marks a slot that was
never saved (`Точка / не сохранена` where the coordinates stand), and a refused GO! shows the reason in the hint
row for three seconds: `Точка не сохранена`, `GPS недоступен!` or `Сохранение точки...`; the log gets it too.

The SOS page is in Russian: `Отправить SOS` / `Отменить SOS`, `Нажми для отправки`, `> SOS ОТПРАВЛЕН! <`,
`SOS ОШИБКА!` (`Сигнал бедствия` beside the badge on colour panels).

The NAV page is in Russian: `ПОЕХАЛИ!` / `СТОП`, `Держи - сохранить`, `Подтвердить?`, `Сохранено!`, `Нет фикса
GPS`, `Ожидание GPS...`, `СОХРАНЕНО!`, `НЕ ТУДА!`, and the distance row `2.34 км  СВ`. The large readout while
navigating stays `2.34 km` / `NE`: its 20x32 font has no Cyrillic.

## Larger coordinates on the NAV page

With navigation off, the NAV page draws the point's coordinates in the largest magnification of the 6x8 font
that fits both rows across the screen and between the distance row and `ПОЕХАЛИ!`; a 128x64 OLED has no room for it
and keeps the page font.

## Boards without a screen carry no screen code

T1000-E, ThinkNode M3 and the headless repeaters no longer build the page state, the render and splash timers,
the radio and GPS pushes to pages, or the actions only a screen raises (GEO, waypoints, NAV save and GO!, BLE
and offgrid toggles, the joystick settings): about 2.5 KB of flash and 700 bytes of RAM back on the T1000-E
and the M3.

## Joystick boards link again

Wio Tracker L1, L1 1W, GAT562-30S and ThinkNode M9 failed to link since the 1.18.3 port: the companion seeds and
forgets conversations through `ui_seed_chat()` / `ui_forget_chat()`, which only the button UI and the headless
stubs defined. The joystick UI, which has no feed, now has them as no-ops.

## Repeater and room server screens in Russian

The STATUS page reads `РЕПИТЕР` on a repeater and now `СЕРВЕР` on a room server (it said REPEATER on both),
`Работа: 2д 3ч 15м`, `Время: 14:05:33 UTC+5` / `Время не задано` and `Батарея: 85% (4012мВ)`; the bridge pages read
`Мост: ВКЛ (подкл)`, `Приоритет`, `Задержка`, `Переслано`, `Пропущено`.

## Page titles in Russian

The page name a 64x32 panel flashes on a page change is in Russian (СООБЩЕНИЯ, ЧАТЫ, ТРЕКИНГ, НАВИГАЦИЯ,
ГЕОЗОНА, ЗВУК, ПОДСВЕТКА, РАДИО, ВЫКЛЮЧЕНИЕ ...); SOS, GPS, LEDS, ADVERT, BLUETOOTH, WIFI, OFFGRID and DFU stay.

## E-paper turns 180 degrees

`set display.rotate on` now works on SSD16xx e-paper (ThinkNode M1, M5, M8, T-Echo), which used to answer
`Error: this panel cannot rotate`. The turn is 180 degrees from the panel's mounting (the devicetree `rotation`,
270 on the M1, M5 and M8, 180 on the T-Echo); the next frame goes out as a full refresh. On the M8 it is
НАСТРОЙКИ → Экран → Поворот.

## Accelerometer: one shared stream

The fall detector no longer reads the accelerometer itself. A shared stream owns the chip and hands its samples to
every user (the fall detector, the M8's wrist raise and double tap). On the SC7A20 (ThinkNode M3, M8) the chip
runs at 50 Hz into its own FIFO and the node empties it every 240 ms, instead of waking 50 times a second for one
sample each; while the double tap listens it runs at 400 Hz, emptied every 60 ms. The chip is powered down when no
user needs it. The T1000-E's QMA6100P is read as before.

## M8: light on a wrist raise or a double tap

НАСТРОЙКИ → Подсветка has Подъём запястья and Двойной тап (`set bl.wrist on|off`, `set bl.tap on|off`, off by default).
A wrist raise lights the display when its face turns up from vertical and stays there for a moment; a double tap is
two quick knocks on the case with the face up, found in the raw samples (the chip's own tap detector never fired
on the M8). Walking, waving and dancing do not count. Both act only on the clock face, keep the accelerometer on
only while it is up, and light it as a key press would, so the backlight setting and the night window still
apply. Switching either one in the menu plays the LEDS on/off tune. Only on a watch with an accelerometer (the M8).

## M8: a bolt on the clock face while charging

The clock face shows a lightning bolt between the battery and its percentage while USB or a charger powers the
watch.

## The M8 CLOCK page in Russian

The CLOCK page, titled НАСТРОЙКИ, reads Часы (Отображать через `10с`, Часовой пояс `UTC+3`, Формат времени `24ч`/`AM/PM`,
Вид даты `дд.мм.гггг`/`гггг-мм-дд`), Будильники (Будильник 1..5), Подсветка (Таймаут, Яркость `50%`, Яркость ночью `10%`,
Ночной режим, Ночь с / Ночь до `23:00`/`8:00`/`ВЫКЛ` (`11:00 PM`/`8:00 AM` with the AM/PM format), Подъём запястья, Двойной тап, Зарядка `Дыхание`/`ВКЛ`/`ВЫКЛ`),
Экран (Поворот `0°`/`180°`, Энкодер `По часовой`/`Против часовой`) and Оповещения (Звук `ВКЛ`/`ВЫКЛ`, Вспышка
`ВЫКЛ`/`TX`/`RX`/`ВКЛ`, Падение, Чувствит. `1`–`5`). Each row runs the CLI command that sets it
(`tz.offset`, `nightmode`, `bl.night_start`/`bl.night_end`, `bl.night`, `bl.wrist`, `bl.tap`, `leds`/`leds.radio`, `fall`, `fall.sens`,
`display.rotate`, `input.rotate`) on the main thread, with the same checks, and saves to `prefs.json`. `input.rotate` now also reverses a
rotary encoder's turn, on every board that has one. The hints are
`Нажми для выбора`, `Открыть / E - назад`, `Изменить / E - назад`. The clock face's uptime reads `2д 3ч 15м`.

## Power off in Russian

The first page (MESSAGES) reads `Сообщения: 3`, `< Подключено: BLE >` / `Ожидание приложения`, `OFFGRID: ВКЛ` and
`Работа: 2д 3ч 15м`; PUBLIC shows `(нет чатов)` / `(нет сообщений)` and the hint `Держи - открыть`
(`Нажми для выбора` on the M8).

The Power Off page reads `Выключение`; the frame a manual power-off leaves is `ВЫКЛЮЧЕНО`, the auto-shutdown one
`Батарея 3.2В` / `Выключение`, the CLI one `Батарея 3.9В` / `Удалённое выкл.`, all with `Работа 2д 03ч 15м` at the
bottom. These frames are now centred by character, not by byte.

## Press hints at the bottom of the screen

Every page's press hint (`Включить трекинг`, `Выключить GPS`, `Включить LEDS` ..., `Нажми для отправки`, `Нажми запуск`, `Нажми для 50%` ...) now sits on the
bottom row, centred, as on the GPS page; the result that replaces it shows there too, in Russian (`>>> Отправлен! <<<`, `> Flood отправлен! <`, `SOS ОШИБКА!`; the arrows go
where the line would not fit). The BUZZER page is in Russian: without a vibration motor `Звук: ВКЛ`/`ВЫКЛ` and `Включить звук` /
`Выключить звук`; with one `Звук: звук+вибро` and `Нажми для вибро` (`вибро`, `тихо`, `звук`; the `buzzer` CLI keeps
its English names). The rest of a centred page is centred in the space above it.

## The DFU page asks for USB

Without USB the DFU page no longer offers a bootloader nobody can reach: it shows `Подключи USB-кабель` under
`DFU MODE` (the page's new title, also the joystick menu item and the frame left on screen in the bootloader), no press hint, and ignores presses; plugging the cable in brings back `Войти в DFU` within
about five seconds. The joystick UI's DFU item says `Please connect USB` when confirmed without it. Boards that
cannot tell USB from battery (no VBUS detect, no detect pin) enter DFU as before.

## ThinkNode M1: DFU by holding the page button on USB

On USB, holding the page button for a second enters the UF2 bootloader, as `start dfu` (the M3 and
T1000-E hold their key the same second). On battery the hold does nothing new.

## Elecrow ThinkNode M8 (source-only)

New board `thinknode_m8`: the nRF52840 + SX1262 watch with a 1.54" e-paper, AG3352Q GNSS, PCF8563 RTC,
buzzer and QSPI flash. After `clock.timeout` seconds without a press (default 10) the screen shows
a clock face: the time (HH:MM) in large digits, the date (07.12.2026) and the battery charge, redrawn every
minute even after the screen times out, without lighting the frontlight. A press lights the screen, the next one (while lit) shows the menu.
The encoder push is Enter; turning the encoder pages.
Not tested on hardware and not in releases yet.

## ThinkNode M8: encoder rotation, fall detection, a fuller clock face

- Turning the encoder flips the pages. On the PUBLIC page a short encoder press enters the list (Public is
  highlighted): turning walks the conversations, a press opens one, turning then pages through it, a press
  opens the quick replies and a press sends the chosen one. Button E goes back a level: replies, conversation,
  out of the list. Like a press, a turn first wakes the screen.
- Elsewhere button E no longer pages: a short press lights the screen and the frontlight for `bl.timeout`, the
  clock face included (it stays up). Held 1 s with USB connected (as the M3 and T1000-E), it reboots into the UF2 bootloader, as
  `start dfu`. To leave it: eject the `ThinkNodeM8` drive, press RESET once, or unplug the cable and plug it
  back in with E held (eject and replug need the M8 bootloader with `dfu-exit.patch`).
- The on-board SC7A20 accelerometer now feeds fall detection: `fall on`, `fall.sens`, as on the ThinkNode M3.
  Off by default; while off the accelerometer is put in power-down.
- The clock face: top left a battery icon filled to the charge and the percentage; top right an icon for each
  thing that is on — BLE (the rune between dots while a phone is connected), tracking, geofence, navigation and
  the GPS (filled with a fix) with the number of satellites (hidden at 0; refreshed with the face, at least every
  minute). Between the top row and the time an envelope with the number of messages waiting for the app
  (while there are any); under the time the uptime, centred. The date is larger and one row higher.
- After a power-off the M8 powers on by holding button E and the encoder push together for a second; either
  alone, or a short press, leaves it off. Plugging in USB powers it on as before. Needs the M8 bootloader with
  `wake-off-no-dfu-button.patch` (`zephcore/tools/bootloader_thinknode_m8/`): E is its DFU button, and an
  unpatched one takes the held E for DFU and stays in BLE OTA.
- The first MESSAGES page is gone on the M8: the clock face shows its content. The menu starts at the chats
  (PUBLIC); SOS is sent from the SOS page.

## Backlight brightness and a day/night window

On the ThinkNode M8 the frontlight dims: `set bl.brightness <1-100>` (default 100 %), and a press on the
BACKLIGHT page steps off -> 10 -> 20 ... 100 % -> off. On every board with a separate backlight,
`set bl.night_start <H:MM>` and `set bl.night_end <H:MM>` set the night of `nightmode` (below) in local time
(`23:30`, `7:00`), by default 23:00 .. 8:00. Start equal to end is no night. In the help the backlight settings moved to `help light`.

While the ThinkNode M8 is on USB and its screen has gone dark, the frontlight slowly fades in and out
(2.4 s up, 1 s at full, 2.4 s down, 1 s dark; easing into full brightness rather than jumping to it; up
to `bl.brightness`), a full cell included.
Button E steps it: lit all the time, then dark, then breathing again (the `bl.charge` setting, saved).
It stays dark when the backlight is switched off or at night; the encoder lights the screen
as usual and the charge light resumes when it times out.

## ThinkNode M8: NAV page entered with the encoder

On a board with an encoder (the M8) a press enters the NAV page (it reads `Нажми для выбора` until then); inside, the encoder walks the
points round both ways, a press runs GO!/STOP (or confirms a save), the hold saves the point as before, and
button E leaves. Boards without an encoder keep their NAV keys.

## GPS page shows the fix

The GPS page is in Russian. With a fix it shows the position (`43.24112,76.92730`, five decimals),
`Спутники: N (FIX)` and `Высота: N м`; searching, `Поиск... спутн: N` and `Фикс: 3м 20с назад`; between searches,
`Поиск через: 5м 00с`; with the GPS on, a last row gives the duty in effect (`Опрос: раз в 5м 00с`,
`Опрос: постоянно`, as `get gps duty`); a blank row follows `GPS: ВКЛ/ВЫКЛ` where there is room, and `Выключить GPS` /
`Включить GPS` is always at the bottom. The UI now gets the position in 1e-7 degrees (it was milli-degrees).

## TRACKING page shows the group

A board whose GPS receiver is in the devicetree but did not answer at boot (not fitted) now skips the TRACKING,
NAV and GEO pages, as a board without one never had them; the GPS page stays and says the GPS was not found.

The TRACKING page is in Russian and names the tracking group before the interval: `Трекинг: ВКЛ`/`ВЫКЛ`,
`Группа: #tracks` (as `get tracking.group`, a long name cut to the panel width with `...`, never wrapped), its
kind on a row of its own, `Тип: публичная` or `Тип: приватная`, and `Интервал: 5 мин` (`1 час`, `2 часа`,
`1 ч 30 мин`); it follows `set tracking.group`, `tracking.private` and `tracking join`. A panel without room
for the four rows and the press hint (128x64) drops the hint.

## GEO page

The default geofence radius is now 300 m (was 3 km); a node that saved a radius keeps it.

The joystick UI (Wio Tracker L1, L1 1W, GAT562-30S) has it too: Tools → Geofence shows the same rows, OK
toggles geo, a long OK saves the centre, Back returns. The `geo` CLI was already on every companion with GPS.

`geo on` and `geo off` now beep six times before the rising or falling tail, as tracking (2), LEDs (4) and
GPS (5) do, from the button and from the CLI (silent remote commands stay silent, as for tracking).

On every companion with a screen and GPS, a **GEO** page follows NAV, in Russian: `Геозона: ВКЛ`/`ВЫКЛ`, the centre
(`lat,lon`), `Радиус: 1.0 км` and where the node is — `Внутри: 420 м` / `Снаружи: 30 км` — outside, the distance to
the zone's edge (the way in); inside, to its centre, or `Зона: нет фикса`. A press turns geo on or off, as
`geo on|off` does; a hold (`Держи - сохранить`, as the NAV point save) saves the current position as the centre,
as `set geo.center`: it waits for a fresh fix with `Ожидание GPS...` in place of the centre (the press hint
hidden), then shows `Центр сохранён!` or `Нет фикса GPS` (`Сейчас нельзя!` while navigating or tracking). It refreshes on every fix and on a new centre or
radius.

## ThinkNode M8: CLOCK settings page and the `clock` CLI group

The BACKLIGHT page is replaced on the M8 by a **CLOCK** page that nests like the chat list: a short encoder press
enters it (sections **Watchface**, **Backlight**, **Format**, **Alerts**), another opens the section, the encoder walks the
settings and a press steps the highlighted one; button E goes back. **Watchface** holds **Timeout** `10s` — the
clock face delay (`clock.timeout`): 5 → 10 → 15 → 20 → 30 → 45 → 60 → 120 → 300 → 5 s. Backlight holds:

- **Brightness** `20%` — 10 → 20 … 100 % → Off → 10 (Off is `bl off`).
- **Timeout** `10s` — the backlight timeout (`bl.timeout`, default 10 s): 3 → 5 → 10 → 15 → 20 → 30 → 60 → 3 s.
- **Charge** `Fade` — the charge light: Fade → On → Off → Fade.

A second section, **Format**, holds **Time** `24h` — 24h ↔ 12h — and **Date** `dd.mm.YYYY` — dd.mm.YYYY ↔
YYYY-mm-dd (CLI `get/set date.format dd.mm.yyyy|yyyy-mm-dd`). On 12h the clock face shows `H:MM` (12:00 at noon
and midnight) with `AM`/`PM` on the row above, at the right of the digits; the top bar and the other pages stay on
24 hours. CLI: `get/set clock.format 12|24` (default 24).

**Alerts** is the BUZZER (Alert) screen moved into CLOCK on the watch: the item **Buzzer** shows `On` or `Off` and
a press toggles it (On → Off → On), with the usual confirmation. The separate screen is gone from the watch's menu; other boards keep it.

The same settings are a new CLI group, `help clock` (the brightness is `bl.brightness`, default 50 on the watch):
`get/set clock.format 12|24`, `get/set date.format` and `get/set clock.timeout` — still the clock face delay, now 5-300 s,
default 10. The new defaults reach a node with no saved value; one that already saved 30 s / 100 % keeps it.
`bl [on|off]`, `bl.timeout`, `bl.night_start`/`bl.night_end` stay as they were, on every board with a controllable
backlight, and `bl.brightness` on every PWM one. The charge light is `get/set bl.charge fade|on|off` (default
fade; saved; button E on charge with the screen dark steps and saves it too), in `help light`, on every board with
a PWM backlight and no LED, in every role — the charge light itself is now on by default there.

## LiPo profile: auto-shutdown at 3.3 V, never below 3.2 V

On boards with the LiPo profile (`CONFIG_ZEPHCORE_BATTERY_LIPO`: ThinkNode M1, M3, M8, T1000-E and LilyGo T-Echo) auto-shutdown
defaults to 3300 mV, and `autoshutdown.threshold` and `chargewait.threshold`
accept 3200..4200 mV, protecting their LiPo cells. A node that already saved the old 3200 keeps it
(`set autoshutdown.threshold 3300` changes it); a
lower value saved before rises to 3200 at boot and auto-shutdown stays on. Other boards keep 2800.

## ThinkNode M3: AHT10 back in telemetry

The M3's AHT10 had not been read since the 1.18.0 port: telemetry carried no
temperature or humidity, and the SOS, fall and power-off notices showed the MCU
temperature instead. It is now its own sensor driver (`aosong,aht10`, with the
0xE1 calibration and the −5 °C offset): temperature and humidity go out on
channel 2, and the notices use them again.

## No LED page or commands on boards without LEDs

A board with no LED (the ThinkNode M8) no longer shows the LEDs page or accepts `leds`, `get/set leds`,
`leds.hb`, `leds.radio` and `leds.brightness`; the help lists none of them.

## ThinkNode M1 and T-ECHO stay off after Power OFF

After a power-off (`shutdown y`, auto-shutdown or the button) a button press no longer wakes the M1, as on the
T-ECHO; RESET or plugging in USB powers it on. On the T-ECHO the backlight touch pad no longer wakes it after a power-off either.

## Shutdown screen on e-paper

`shutdown y` (or `poweroff`) from any CLI — USB, the app, or LoRa on a repeater or room server — now leaves the
same kind of screen on an e-paper display: `Батарея 3.9В` / `Удалённое выкл.` and the uptime at the bottom. It
stays visible after the power-off.

## ThinkNode M1 battery ADC as MeshCore

The M1 reads its battery as MeshCore's ThinkNodeM1Board does: 3.0 V ADC range (gain 1/5) and the 2:1 divider,
multiplier 6000, instead of the author's 3.6 V range and 7236. Uncalibrated readings move down by about 0.5 %
(about 20 mV at 4.1 V). An M1 calibrated with `set adc.multiplier` under the old settings reads about 6/5 of the real
voltage after the update: reset it with `set adc.multiplier 0` and calibrate again.

## T-ECHO battery: generic curve

The T-ECHO now uses the generic Li-ion curve (100 % at 4190 mV), as the author's firmware does, instead of ours
(100 % at 4100 mV): from 0 to 90 % nothing changes, a full charge (about 4.10–4.15 V) shows about 93–97 % rather than
100 %. The battery ADC stays as MeshCore reads it (3.0 V range, multiplier 6000).

## ThinkNode M6 shows the charge on USB

With USB connected the M6 blinks the charge level on its red LED instead of the heartbeat, as the T1000-E and the
XIAO do: one blink under 50 %, two under 75 %, three above, solid red when full. Solar charging does not change
the heartbeat. The red low-battery warning now starts below 20 % (was 15 %), as on the other boards with this scheme.

## Charge indication shows even with `leds off`

On every board with a charge indication on USB (ThinkNode M3 and M6, XIAO nRF52840, T1000-E, T-ECHO) the charge
blinks and the solid light for a full cell now show even after `leds off`. The heartbeat, unread blinks and the
radio LED stay dark as before.

## Remote `help rf`: one `get/set` per setting

The repeater's LoRa `help rf` no longer glues settings under one `get/set:` line: each has its own `get/set`, as
in the companion's help. The rarer settings moved to `help rf.adv`; the last line of `help rf` points to it.

## Remote help: no `lbt` group, `help cad` one setting per line

`get/set cad.ceiling` moved into `help cad` (on every radio; on SX127x it is the only line there), `get lbt.stats`
into `help stat`, and the `lbt` group is gone. `help cad` now lists one `get/set` per setting instead of the glued
`set cad.auto|offset|busycap|probe.interval`.

## Repeaters wait for charge: `chargewait`

A repeater on a low battery can now step back until it is charged. `chargewait on` turns it on (off by
default), `set chargewait.threshold <mV>` sets the threshold (2800–4200 mV, default 3400; 3600 on the ThinkNode M6, where 3400 mV is nearly empty). Below the threshold, three
readings in a row 30 s apart and only on battery, the repeater stops forwarding, turns the GPS, LEDs and buzzer
off (where fitted) and turns mesh time sync on. Once the charge is 5 points above the threshold's charge, everything
goes back to what it was before. The repeater announces both in `alerts.group`: `Ожидание заряда!` on entry,
`Заряд восстановлен!` on exit, with the charge, voltage, temperature, uptime, on exit also `💤` how long the wait
lasted, and what is on or off after the change, one line each (`🗣️` repeat, `💡` LEDs, `🛰️` GPS where fitted, `ON` or `OFF`). Until then these settings cannot be changed: the commands reply
`Error: chargewait active` and the buttons are ignored; `chargewait off` ends the wait at once; bare `chargewait` shows the state. A reboot in
the middle keeps the wait and still restores the settings afterwards. `bat` ends with the state of the wait
(`chargewait: on, 3400 mV, waiting until 25%`).
The commands are in the USB help and in `help bat` over LoRa; the battery alerts moved from `help bat` to the
new `help alerts` group (after `access` in `help`), `messages.group` is now `alerts.group`, and
`get/set battery.stats` is now the command `bat.stats [on|off]` (in `help alerts`), `get/set battery.alert` the
command `bat.alert [on|off]`, `battery.alert.interval` / `.threshold` are now `bat.alert.interval` / `.threshold`, and `get/set autoshutdown` is now the command `autoshutdown [on|off]` on every role, companion
included, with the cutoff in the new `get/set autoshutdown.threshold` (2800–4200 mV; a node saved with
auto-shutdown on keeps its cutoff), both in `help bat` after `chargewait`; they exist where `autoshutdown` does (nRF52 by
default).

## Remote CLI of repeaters and room servers

`autoshutdown` and `set repeat on|off` (the off-grid switch, on boards that have it) now run from a remote
contact too, as `leds` and `bl` already did. The remote `help` changes: `help batt` is `help bat`, the
`flood.*` settings moved from `help mesh` into the new `help flood`, every setting in `help mesh`
and `help ui` has its own `get/set` line, the `get/set` bridge settings of a repeater-bridge moved from `help bridge` into `help bridge.cfg` (one `get/set` line each), and `help ui` no longer lists `leds [on|off]` and `bl [on|off]`
(they still work).

The remote `help` of a companion changes the same way: `help rf` lists one setting per line (`get freq`, `get radio`, `get tx`, `get/set af`, ...) and its advanced settings (`extra.sf`, `int.thresh`, `radio.rxgain`, `radio.fem.rxgain`) moved into the new `help rf.adv`,
`help mesh` is now `help advert`, with a `get/set` line per setting (`meshtimesync` moved to `help sys`, after `tz`), and the `flood.*` settings moved into the new `help flood`.
`set tracking.interval` and `get/set v.batteryalert` no longer run from a remote contact (`get tracking.interval` still does). `bat` runs remotely and is the first line of `help power`. `clock sync`, `time <epoch>` and `get/set tz.offset` no longer run from a remote contact and are gone from the remote `help sys`; `get bootloader.ver` no longer runs remotely either, and `get dc.restarts` moved from `help sys` to the end of `help stat`. `autoshutdown.alert on|off`, `set wifi.enabled` and `get/set` of `display.rotate`, `input.rotate` and `v.contact` no longer run from a remote contact either (bare `autoshutdown.alert` and `get wifi.enabled` still do).

## Geofence: `geo.center`

`geo.point` is now `geo.center`. A bare `set geo.center` takes the center from the GPS, waits for a fix like `wp save`
and confirms with the save melody, exactly as `geo save` does (`geo save` stays). `set geo.center <lat>,<lon>`
overwrites the center by hand, also with the melody. `geo save`, a bare `set geo.center` and the coordinate form all
run from a remote contact.

## Deleted chats leave the companion's list

A channel or contact deleted in the app (`set channel` with another or an empty name, `remove contact`)
now disappears from the screen's chat list with its messages; until now it stayed there
until the next reboot. A conversation open on screen is closed when the list shrinks.

## Radio presets: the ShadoW profiles are back

A node with no saved radio settings (a fresh one, or after a prefs reset) starts on 867.935 MHz, 62.5 kHz, SF8, CR 4/8;
the 433 builds on 434.030 MHz with the same bandwidth, SF and CR. The port onto the author's 1.18 had replaced them with
869.618 MHz, SF7, CR 4/5. Repeaters, room servers and observers take the same profile; an observer used to start on CR 4/5, now it uses CR 4/8 like the rest.
A node that saved its radio settings keeps them through the upgrade.

## Timezone defaults to UTC+5

A node with no saved timezone starts at `tz.offset` 5 (it was 0, UTC). A saved choice, `0`
included, is kept through the upgrade.

## Find-me plays the whole Mario phrase

`findme` now plays the Super Mario Bros. intro, its first phrase twice and the
second phrase, in time: the intro had lost a beat before the high G and the
triplet was played as three straight notes. It runs 22 seconds and the reply
says so.

## CLI help in a fixed order

USB `help` on a companion lists the commands first and then every `get/set` setting in one
alphabetical block; `geo.point` and `geo.radius` moved into that block. On repeaters and room
servers the commands end with `tempradio` and `time`, then come all `get`, all `set` and all `get/set`
lines, each alphabetical; the neighbor commands follow `clock sync`, `password <value>`, `power` and
`powersaving` follow `gps`, `sensor` comes before `setperm`, and the tail runs `stats-*`, `clear stats`, `start dfu` and `reboot`;
`gps` is one line there. On repeaters and room servers `bl [on|off]` comes before `gps`, followed by `leds [on|off]`, and every list of alternatives in the USB help is written in
brackets, as `gps [on|off|sync|setloc|advert]` already was (`region [def|get|put|remove|list|load|save]`, `powersaving [on|off]`,
`bat.stats [on|off]`). The remote (LoRa) help writes its alternatives the same way (`gps [on|off|sync|setloc|advert]`,
`region [def|get|put|remove|list|load|save]`, `powersaving [on|off]`, `bridge [on|off|ping|unpair|bonds]`). The app CLI groups list commands before
their settings and the settings alphabetically, `wifi` reads `get`, `set`, then
`get/set`, and the quick-reply group is now `help quick-reply`, right after
`mesh`; the `reply get|set` commands themselves are unchanged. Every help lists `buzz`,
`leds` and the Fall commands only where the board has a buzzer, a heartbeat LED or an
accelerometer.

## `bat` on every role

`bat` (was `battery` on repeaters) now answers on companions and room servers too, not only on repeaters:
`battery: 3.98 V (82%)`, or `battery: unavailable` on a board without a battery
ADC. The percentage comes from the board's battery curve. Repeaters and room servers answer
with uptime and the alert settings as well, and a room server now posts the same low-battery
alert to a group as a repeater does, configured with `bat.alert`, `bat.alert.threshold`,
`bat.alert.interval` and `alerts.group` (default group `#repeaters`).

`bat.stats on` (off by default) on repeaters and room servers collects the battery voltage
through the local day (`tz.offset`) and, at 00:00, posts it to `alerts.group` as one message:
`🔋 Заряд:` and a line per 4 hours, `00-04 3.98->3.94V` (first and last reading of the window;
windows without readings are left out). The statistics live in RAM and start over after each post or reboot.
`stats-charge` prints the day collected so far, without the name and header, as `[00-04] 3.98V -> 3.94V`.

## The button wakes the board from Power OFF again

A board woke by its button after Power OFF only when the build knew its `sw0` node had no
`zephcore,no-wake-after-poweroff` opt-out, and that check was true everywhere: the wake source was
never armed, so the T1000-E, which has no RESET button, stayed dead after a power-off. The opt-out
now reads the property's value, so only the T-Echo keeps reset-only power-on.

On the T1000-E the sensor rail (P1.6) and the sensor enable (P0.4) are on only while the fall
detector holds them, or while a battery or analog read does; they no longer stay powered through
Power OFF.

## The startup chime comes first

The companion plays the startup melody as soon as the saved sound mode is read, before the
contacts, channels and identity load and the radio starts; it used to play after all of them.
The boot advert goes out right after, as before.

A power-off, by the button or by the low-battery cutoff, no longer waits a fixed 8 seconds for the
last advert and the notices: it powers off as soon as they are on the air; the v-contact copy for the
app is not waited for (8 s stays only as the upper bound for a busy channel). The v-contact notice
is queued first and the advert last, so the app gets its copy while the packets are on the air.

## Private tracking group

The tracking group can now be a real private group instead of a public
`#hashtag`. A public channel derives its key from its name — anyone who knows
the name reads the traffic. A private group carries its own 16-byte key.

- `set tracking.private 1` turns the current group private, minting a random
  key when the group has none yet — the reply carries it for the invite.
- `get/set tracking.group.key` reads or sets that key (32 hex chars);
  `tracking.group.key: group is public` while there is none.
- `set tracking.private 0` turns the group back into its public `#name` form.

A freshly generated key reaches the family as two vContact notes — `🔑 Трекинг-группа "name"` and, separately, a paste-ready `tracking join ZJ1…` command — the key itself never leaves local CLI. Members join with that
one command: it previews the group name and a key mask (`0f3c…4f60`) for a voice
cross-check, and `tracking join y` confirms, creates the group and reboots. A
bare `tracking join` re-emits the slip for the current group at any time (same
key, no rotation; a public group's slip carries no key — its key derives from
the name), and `get tracking.group` shows the form:
`tracking.group: #семья (public)` / `tracking.group: семья (private)`.

The tracking commands moved into their own `tracking` help group, listed before
`geo`. The key is kept in prefs.json as well: a lost group channel is rebuilt on the
next tracking or nav send with the same key. The key reaches family devices
through the phone app (companion channel sync);
the node only stores it in its channel table. Key commands — `get/set
tracking.group.key`, `set tracking.private` and `set tracking.group` with them
(its reply carries a generated key) — are local-only; the key must never fly
over the air. A group key is shared and cannot be
revoked for one member: removing someone means re-issuing the group.

## Night mode

`nightmode on` (CLOCK → Подсветка → Ночной режим on a watch; off by default) uses the night from
`bl.night_start` to `bl.night_end`. Before, the backlight did not light at all at night, which is
when it is needed most. Now, at night it lights at its own brightness, `set bl.night <1-100>` (default 10 %,
Яркость ночью 5 → 10 → 20 → 30 → 50 % on the watch), while the transmit/receive flashes, the message blink, the
charge light and the buzzer stay off; vibration stays. The night is 23:00 .. 8:00 by default (a window
cleared to start equal to end gets it back when night mode is switched on from the watch). Every role on boards with a separate backlight; `help light`.

The backlight help group `ui.bl` is now `light` (`help light`), and `leds.hb` is listed only on boards with a
heartbeat LED (not on the ThinkNode M8, whose `leds [on|off]` and `leds.radio` drive the frontlight flash).

## M8: alarm clocks

Five alarms on the watch: CLOCK → Будильники → Будильник 1..5 (on/off, hour, `7 AM` with the AM/PM format, minutes in 5 min steps,
repeat once (the default) / daily / weekdays / weekends, tune: Super Mario, Nokia Tune, the Moonlight Sonata, Für Elise or
Love&Hate, Mnogotochie,
with a preview), or `alarm`, `set alarm.<n> 7:30`,
`set alarm.<n>.days mo,we,fr`, `set alarm.<n>.melody 3`, `set alarm.<n>.name На работу` (`help alarm`). Each alarm
has a name, «Будильник 1».. by default: the list, the first row of an alarm and the ringing screen show it, cut to
the panel's width. An alarm rings past the mute and night
mode, the tune over and over for at most 2 min, the backlight blinking (at night too), the display showing the time and the date where the clock face has them,
a bell above the time and the name, larger, under it; button E or
`alarm stop` stops it, the encoder's press snoozes it 5 min (a press held 1.5 s stops it too). A once alarm switches itself off after it rings. On any watch with a buzzer.
A watch with a vibration motor also buzzes each second while an alarm rings, whatever the notification mode.

## M8: hourly chime, stopwatch and timer, sunrise and sunset

- CLOCK → Оповещения → Каждый час, or `set hourbeep on|off`: two short high beeps at the top of every hour, not
  with the sound off or at night. Off by default.
- Two new pages after GPS: СЕКУНДОМЕР (a press starts or pauses it, E resets it; a beep and a
  flash of the backlight each full minute) and ТАЙМЕР, a countdown
  of 1 to 120 min (1 by default): its length, start/pause and reset; both keep running off their page, and a
  timer that runs out rings like an alarm named «Таймер». A start or a pause of either beeps. Not kept over a reboot. The clock face does not
  cover these two pages, nor НАВИГАЦИЯ.
- The clock face shows the sunrise and sunset at the node's position (`set lat`/`set lon` or the GPS) under
  the time, `Полярный день` / `Полярная ночь` beyond the polar circle, and the uptime moves to the bottom row;
  without a position the uptime stays under the time.

## Chat list: the unread count stays on its row

A long chat, group or room name with unread messages pushed « (2)» onto the next row, over the next name. The
name is now cut to the panel's width short of the count, on every board.

## Boards with a screen: taps only turn pages

Heltec T114, Heltec T1, Heltec T096, Heltec Wireless Tracker V2, Wio Tracker L1 (and L1 1W) and GAT562 30S toggled
the LEDs, the sound, GPS and advert with 2 to 5 taps; on T114 and T1 two taps therefore could not leave a
conversation or go back a page. Every board with a screen now has the T-Echo ladder: 1 tap next page, 2 taps back
(the previous page, out of a conversation, the previous row, the next NAV waypoint). The LEDs, the sound, GPS,
tracking and advert are on their pages or in the menu. Boards without a screen keep their taps.
