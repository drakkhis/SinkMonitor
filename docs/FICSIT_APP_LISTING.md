# ficsit.app (SMR) Submission Kit — AWESOME Sink Monitor (`v0.1.5`)

Use the fields below when creating or updating the mod listing on **https://ficsit.app/**.

---

## 1. Create Mod Form Fields

- **Name:** `AWESOME Sink Monitor`
- **Mod Reference:** `SinkMonitor`
- **Short Description** *(112 / 128 chars)*:
  ```text
  Adds a placeable telemetry terminal tracking live Items/min, Points/min, coupon progress, and active AWESOME Sinks.
  ```
- **Suggested Tags:** `Logistics`, `Quality of Life`, `UI`, `Multiplayer`, `Telemetry`
- **Mod Icon / Logo File:** [`docs/SMR_Logo.png`](file:///mnt/Workspace/Antigravity/SatisfactorySinkMonitor/docs/SMR_Logo.png)
- **Gallery Image / 3D Model Preview (Optional):** [`docs/renders/terminal_turnaround.png`](file:///mnt/Workspace/Antigravity/SatisfactorySinkMonitor/docs/renders/terminal_turnaround.png)
- **Source URL:** `https://github.com/drakkhis/SinkMonitor`

---

## 2. Full Description (Copy-Paste Markdown)

```markdown
**AWESOME Sink Monitor** adds a placeable **AWESOME Sink Monitor Terminal** to your factory so you can monitor everything your AWESOME Sinks are shredding in real time — without running between belts or guessing bottlenecks.

![AWESOME Sink Monitor Terminal Turnaround](https://raw.githubusercontent.com/drakkhis/SinkMonitor/main/docs/renders/terminal_turnaround.png)

---

### Features

- **Real-Time Sink Telemetry (1m / 5m / 10m Rolling Average):** Tracks exact **Items/min**, **Points/min**, **Session Total**, and save-persisted **Lifetime Total** across selectable `1m`, `5m`, and `10m` toolbar averaging windows for every item fed into any AWESOME Sink.
- **Coupon Progress Strip & Live ETAs:** Displays points remaining to your next FICSIT Coupon, fill progress bar, and live ETA (`~Nm SSs`) at your current point rate for both the **Standard Track** and **Alien DNA Exploration Track**, plus printable **Coupons Ready**.
- **Works With Vanilla & Modded Items:** Automatically discovers all sinkable solid items from the game's Resource Sink subsystem and modded item registry (`UModContentRegistry`), including items registered dynamically by other mods.
- **Searchable, Filterable & Sortable UI:**
  - Instant search box by item name
  - **Active Only** filter toggle
  - Track filter (**All Tracks** / **Standard** / **Exploration / DNA**)
  - Sort by **Rate/min**, **Points/min**, **Point Value**, **Lifetime Total**, or **Name (A–Z)**
  - **Pin / Favorite** important items to keep them sorted at the top
- **Per-Item Active Sink Breakdown:** Click any item to inspect its icon, sink track, point value, totals, and the individual active AWESOME Sinks currently consuming it (with world coordinates and per-sink rate).
- **Multiplayer & Dedicated Server Ready:** Authoritative server tracking with compact replication and RPC support (`Windows`, `WindowsServer`, and `LinuxServer`).
- **Save-Safe Design:** Uses pure C++ descriptors and `TSoftClassPtr` save records — no `ContentLib` dependency and safe alongside content mods.

---

### How to Unlock & Build

- **Unlock Requirement:** Automatically unlocks alongside HUB Tier 2 — **Resource Sink Bonus Program**.
- **Existing / Creative Saves:** Loading a save where Tier 2 Resource Sink (or the AWESOME Sink recipe) is already unlocked automatically grants the terminal schematic.
- **Build Menu:** `Special → AWESOME`
- **Build Cost:**
  - `4×` Reinforced Iron Plate
  - `8×` Cable
  - `4×` Copper Sheet
  - `2×` Quartz Crystal
```

---

## 3. Version Release Upload (`v0.1.5`)

- **Upload File:** [`dist/SinkMonitor.zip`](file:///mnt/Workspace/Antigravity/SatisfactorySinkMonitor/dist/SinkMonitor.zip) (`41.65 MiB`)
- **Archive SHA-256:** `3b2cf50940af522eaa89e2a1a56ffb85484bdb28d54292413e50831ec5966b08`
- **Targets Included:** `Windows` (Steam & EGS), `WindowsServer`, `LinuxServer`
- **Version:** `0.1.5`
- **SML Dependency:** `^3.12.1` (`GameVersion >=520140`)
- **Stability:** `Release`

### Release Notes / Changelog (Copy-Paste Markdown)

```markdown
### v0.1.5 — Dimensional Depot Upload Rates & Active vs. Max Sink Capacity

- Added a **`DEPOT`** upload rate column (`1m` / `5m` / `10m` rolling average, synced to factory simulation time) plus a **`Depot Rate`** sort mode, `FULL` status when at stack capacity, and a **Depot Upload & Storage** breakdown (stored/limit + uploader count and max speed) in the detail inspector.
- Kept the item list focused on sinkable items only, dynamically adding non-sinkable items (tagged **`DEPOT`**) only while they are actively uploading to the Dimensional Depot.
- Upgraded the sink rate column to **`SINK / MAX`** showing active sinking vs. connected conveyor belt/lift intake capacity (amber when below max capacity, mint green when saturated), along with per-sink utilization percentages in the detail inspector.

### v0.1.4 — Factory Clock Sync & Clean Belt Rate Display

- Synced sink telemetry directly to Satisfactory's factory simulation clock (`IFGFactoryTickHandlerInterface::PostFactoryTick`) so 5-minute autosave pauses and frame hitches no longer skew rolling averages.
- Added tight relative display snapping (`±0.15%`, capped at `±4.0`, for multiples of `10` at `>= 60/min`) so full-speed belts (e.g., Mk.6 `1,200/min` or Mk.5 `780/min`) read cleanly despite minor engine micro-loss, while leaving slow/fractional recipes and real shortfalls untouched and displaying `(raw ...)` in the detail inspector whenever snapped.

### v0.1.3 — Jitter Fix & Selectable 1m / 5m / 10m Rolling Averages

- Replaced the incomplete-bucket 60-second counter with a **completed-bucket 10-minute ring buffer** tracking exact `1m`, `5m`, and `10m` rolling averages with session-elapsed warmup normalization — eliminating the 1-second sawtooth jitter on steady belts.
- Added **`AVG: 1m | 5m | 10m`** selector buttons to the terminal toolbar (defaulting to `5m` and remembering your last choice), updating item rates, points/min, active filters, sorting, active AWESOME Sink lists, header totals, and Coupon ETAs consistently.
- Throttled telemetry snapshots and UI refreshes to a calm `1.0s` completed-second cadence (keeping Pin and Reset instant) and added sort tie tolerances to stop closely-ranked rows from swapping positions.

### v0.1.2 — Satisfactory CL520140 / SML 3.12.1 Compatibility Fix

- Rebuilt against **SML `3.12.1`** and **Satisfactory `CL520140`** to resolve an `IFGUseableInterface` vtable ABI shift (`GetDependantHighPriorityReplicationActors` added in `CL520140`) that prevented players from interacting with placed **AWESOME Sink Monitor Terminals**.
- Updated minimum mod metadata dependency to `SML ^3.12.1` (`GameVersion >=520140`).

### v0.1.1 — GC Crash Hotfix

- Fixed a UE 5.6 `DisregardForGC` crash (`EXCEPTION_ACCESS_VIOLATION` inside `SImage::OnPaint` when opening the Build Menu **Special** tab after the ~61-second periodic garbage collection pass).
- Rooted all post-startup dynamically loaded assets (icons, build categories, recipe ingredients, `USinkMonitorUnlockRecipe` subobject, and fallback mesh/materials) via an `FGCObject`-backed referencer (`FSinkMonitorModule::KeepAssetAlive`), and kept widget icon caches rooted until `ReleaseSlateResources()`.

### Initial Release (`v0.1.0`)

- Added **AWESOME Sink Monitor Terminal** buildable (`Special → AWESOME`, auto-unlocked at Tier 2 *Resource Sink Bonus Program* and retro-granted on existing unlocked saves).
- Added live 60-second rolling telemetry for `Items/min`, `Points/min`, session totals, lifetime saved totals, and active AWESOME Sink locations across all vanilla and modded sinkable solid items.
- Added **Coupon Status Strip** showing points remaining, progress bar fill, and live ETA to the next coupon for both **Standard** and **DNA** tracks, plus **Coupons Ready**.
- Added searchable, filterable, sortable, and pinnable terminal UI (`USinkMonitorInteractWidget`).
- Added server-to-client replication, multiplayer RPCs (`USinkMonitorRemoteCallObject`), and `Windows` + `WindowsServer` + `LinuxServer` support (`SML ^3.12.0`).
```
