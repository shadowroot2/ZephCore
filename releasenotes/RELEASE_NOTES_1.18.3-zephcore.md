# ZephCore 1.18.3-zephcore

Tracking decides movement by distance alone, a standstill still reports, and the deferred buffer
keeps two hours of points.

> [!NOTE]
> A normal upgrade keeps your identity, settings, contacts and phone pairing.

---

## Tracking follows distance, not speed

A tracking report now goes out when the position has moved **25 meters over one report interval**
(measurement to measurement; was 50, and 100 while standing). GNSS speed no longer decides
anything: within 25 m a fix is GPS drift, past it the node is walking — whatever the speed says. A
slow walk that used to be filtered out as "standstill" now reports and counts.

- A standstill is no longer silent: a `🅿️ 30м` heartbeat with the coordinates goes out every third
  report interval after the last movement — "not moving for 30 minutes, link is up" — and the number
  grows with each beat (`1ч00м`, `1ч30м`, …). A walk out of a standstill that never reached a
  heartbeat opens with `🅿️ 20м` — how long it sat still; after a heartbeat the walk report is as
  usual. All times use the compact form already known from summaries (`30м`, `1ч05м`, `1д9ч15м`).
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
