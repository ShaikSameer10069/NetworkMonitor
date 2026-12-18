# Firebase Realtime Database publishing

NetworkMonitor can mirror every host's current **UP/DOWN** status up to a
Firebase Realtime Database, so the live picture can be viewed from a phone, a
web page, or another PC without exposing this app's own `RemoteApiServer` to
the internet.

This is **off by default**. Publishing talks to the Realtime Database over its
**REST API** using Qt's own networking (`QNetworkAccessManager`) — there is no
Firebase C++ SDK dependency, so it builds and links under any Qt kit including
MinGW. When disabled or unconfigured, the publisher is a safe no-op.

## Data written

Under a configurable root node (default `network_monitor`):

```
network_monitor/
  hosts/
    192_168_1_10/            # target, with . $ # [ ] / replaced by _
      name           : "Lane 1 ICS"
      target         : "192.168.1.10"
      status         : "UP" | "DOWN"
      responseTimeMs : 12            # -1 when DOWN / unknown
      uptimePercent  : 99.4          # -1 when not yet known
      group          : "Lane > Lane 1"
      updatedAtMs    : 1756531200000 # epoch millis
  meta/
    lastPublishMs    : 1756531200000
  events/                    # append-only log of UP<->DOWN transitions
    -Nabc123.../             # auto push-id key (chronological)
      name           : "Lane 1 ICS"
      target         : "192.168.1.10"
      from           : "UP"
      to             : "DOWN"
      responseTimeMs : -1
      group          : "Lane > Lane 1"
      atMs           : 1756531200000
  history/                   # full change log, pushed on demand (see below)
    192_168_1_10/            # keyed by sanitized target, same as hosts/
      name           : "Lane 1 ICS"
      target         : "192.168.1.10"
      group          : "Lane > Lane 1"
      count          : 2
      updatedAtMs    : 1756531200000
      transitions/
        0: { from: "UP",   to: "DOWN", atMs: 1756531200000, at: "31-08-2026 12:00:00" }
        1: { from: "DOWN", to: "UP",   atMs: 1756531320000, at: "31-08-2026 12:02:00" }
```

The per-host `hosts/` node holds the *latest* snapshot (overwritten each poll).
The `events/` node is written **the instant a host flips UP↔DOWN** and is
append-only, so no transition is ever missed even if the snapshot changes again
before a reader sees it. A host is written on every settled check and removed
from `hosts/` when it's deleted locally.

The `history/` node is a **bulk mirror of the complete local change log**
(`logs.txt`) — every time each host went **down** and came back **up**. It is
written only when you click **Upload All History** in the Remote Access tab, in
one atomic overwrite, so re-uploading just refreshes it to match the current
local log. Where `events/` grows live one push at a time, `history/` gives a
reader the whole per-host timeline in a single grouped read.

## Config: Firebase is the source of truth

The host list and branch/group tree are mirrored to `<root>/config`:

```
network_monitor/
  config/
    hosts/
      192_168_1_10/          # keyed by sanitized target
        name, target, type, extra, group
    branches/                # ordered array of path strings
      0: "Lane"
      1: "Lane > Lane 1"
    updatedAtMs : 1756531200000
```

Behaviour (chosen mode: **Firebase-first with a local cache**):

- On **startup** and on **Reload**, the app pulls `config` from the cloud and
  refreshes the local `ips.txt` / `branches.txt` before loading them. So a
  change made on another machine shows up here.
- After **any add / edit / remove / import / branch change**, the full config
  is pushed back to `config` in one atomic write — the cloud always holds the
  authoritative copy.
- The local files are kept in sync as an **offline cache**: if the cloud is
  unreachable (or the app is a non-Firebase build), the app falls back to them
  and keeps working. Nothing is lost.
- First time you enable Firebase on a machine that already has hosts, the empty
  cloud is seeded from the local list automatically.

The startup cloud read blocks briefly (up to ~4s) before falling back to the
local cache, so a misconfigured/unreachable database can't hang the app.



## One-time Firebase setup

1. Create a project at https://console.firebase.google.com and add a
   **Realtime Database** (Build → Realtime Database → Create). Note its URL —
   either the classic form `https://your-project-default-rtdb.firebaseio.com`
   or a regional form like
   `https://your-project-default-rtdb.asia-southeast1.firebasedatabase.app`.
2. Decide how writes are authorized (the REST client sends whatever you put in
   `authToken` as `?auth=<token>`):
   - **Development / quick demo:** set open rules so no token is needed:

     ```json
     { "rules": { ".read": true, ".write": true } }
     ```

     Anyone with the URL can read/write — fine for a lab, not for production.
   - **Trusted desktop (recommended for a real deployment):** create a
     **Realtime Database secret** (Project settings → Service accounts →
     Database secrets) and put it in `authToken`. It grants full access and
     never expires, so no token-refresh logic is needed. Keep it private.
   - **Locked-down:** write proper rules and supply a short-lived ID token in
     `authToken` (you'll need to refresh it yourself).

## Building

Nothing special — the Firebase publishing is compiled in unconditionally and
only needs Qt Widgets + Qt Network (both already required):

```
cmake -S . -B build
cmake --build build --config Release
```

No SDK download, no `-DUSE_FIREBASE`, no MSVC requirement.

## Turning it on at runtime

Open the **Remote Access** tab and use the **Firebase Cloud Sync** card:
click **Configure…** to open the settings dialog, or edit `firebase.ini` in the
app-data folder (`QStandardPaths::AppDataLocation` — on Windows, typically
`%APPDATA%/NetworkMonitorApp/NetworkMonitor/`):

```ini
[firebase]
enabled=true
databaseUrl=https://your-project-default-rtdb.firebaseio.com
authToken=
rootPath=network_monitor
```

Leave `authToken` empty when using open development rules; otherwise paste the
database secret / ID token. On connect you'll see `[Firebase] publishing to ...`
in the log and the card's status line turns green; on failure it turns red and
shows why (unreachable URL, or an HTTP 401/403 meaning the rules rejected the
request).

### Upload All History

The same **Firebase Cloud Sync** card has an **Upload All History** button. It
reads the complete local change log (`logs.txt`) and mirrors every UP↔DOWN
transition — grouped per host, with the timestamp of each — to `<root>/history`.
It's enabled only once Firebase is connected, blocks briefly while uploading,
and reports how many changes were pushed (or why it failed). Safe to run again
any time: it overwrites the node to match the current local log.

## How it's wired in the code

- `firebasepublisher.h/.cpp` — the whole integration. `initialize()` stores the
  base URL + optional auth token and does a short reachability probe;
  `publishStatus`/`publishEvent`/`publishConfig`/`removeHost` are fire-and-forget
  `PUT`/`POST`/`DELETE` calls to `<databaseUrl>/<path>.json`; `fetchConfig()` and
  `uploadHistory()` are blocking (nested `QEventLoop` with a timeout) — the first
  is the one-shot startup config read, the second the on-demand history push to
  `<root>/history`.
- `MainWindow::setupFirebase()` / `loadFirebaseConfigAndApply()` — read
  `firebase.ini` and call `initialize()`; create the template on first run. The
  publisher is handed to `RemoteAccessWindow`, which owns the UI entry point.
- `RemoteAccessWindow` — the **Firebase Cloud Sync** card (state line,
  **Configure…** → `MainWindow::openFirebaseSettings()`, and **Upload All
  History** → parses `logs.txt` and calls `FirebasePublisher::uploadHistory()`).
- `MainWindow::onCheckResult()` — calls `publishStatus(...)` after each host's
  status settles, and `publishEvent(...)` on an UP↔DOWN transition.
- `MainWindow::removeHostsByTarget()` — calls `removeHost(...)` on deletion.
- Config sync — `syncConfigFromFirebase()` pulls `<root>/config` into the local
  cache at startup; `publishConfigToFirebase()` pushes it back after any change.
