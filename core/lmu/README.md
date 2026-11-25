# LMU Shared Memory compatibility backend

The Windows x64 built-in backend is based on the MIT-licensed wire layout from
https://github.com/TinyPedal/pyLMUSharedMemory/tree/e9b71b65e52a67488eecf70505112ea2921f3b46.
Only fields consumed by C-LMU are represented; unused bytes are opaque.
The exact size and field offsets are asserted at compile time and were compared
with the current locally supplied official SDK's Windows x64 record layout.
The official SDK remains selectable using -DLMU_SDK_PATH=...; the same checks
then verify its ABI. The built-in backend maps LMU_Data read-only and uses
the simulator's native lock for bounded polling. It compares occupied records
rather than depending on a transient Hold/Data notification reaching the UI
thread. It never resets the game's lock or edits event entries. This is a
sampled feed, not a guarantee that every intermediate publish is observed.

Builds using this backend are previews until validated against live LMU.
Matching sizes/offsets does not guarantee compatibility with future game
updates or actual event delivery. No official SDK header is included here.

Configure -DLMU_COMPAT_SHM=OFF without an SDK for a REST-only build.


### Native-primary hybrid sampling

With the existing data_source "rest"/"http" (or "hybrid"), the native
snapshot is authoritative for scoring, session and physics. Native IDs
are used throughout the application, and REST driver IDs are translated
only for commands after matching unique identities and compatible clocks.
REST metadata refreshes at 500 ms intervals (two polls per second, each
with standings and session info requests). No new endpoint is introduced.
A failure of REST does not prevent new native incident samples or standings.
REST control is unavailable without a verified mapping; incident records
remain available. The REST connection is retried after a failure.
SHM has a dedicated worker with a 20 ms target interval, owning all native
handles. A synchronized queue holds up to 256 samples. The application
drains all samples in order after HTTP calls, with explicit overflow/remap
counters and reference-only detector recovery. GUI/camera/autopilot
publishes remain capped at 100 ms. Periodic REST metadata GET requests
run in a second worker with independent WinHTTP handles. REST camera and
replay commands remain serialized on the application thread; acquisition
is independent, but incident processing latency can increase while a
command is pending. Shutdown joins both workers; an outstanding metadata
HTTP request may delay shutdown until its configured timeout. After ten seconds without
a changed native snapshot the worker remaps (including when paused).
During a stale feed the last UI view is retained and driver commands
are withheld. To deliberately use REST classification
without native detection, set data_source to "rest_only" and restart.
This avoids silently switching the ID namespace mid-session.


### Optional broadcast graphics

Use the Overlays menu to enable Race status, Top five and Focused driver
individually, or all at once. All are off by default; Autonomous mode only
is on by default. Uncheck it for manual operation. The windows are detached,
movable and resizable; positions are stored by ImGui, visibility by config.json.
They are opaque native windows, suitable for testing window capture, not
transparent in-game injected graphics. Live panels disappear during managed
replays and when race snapshots stop for more than two seconds. No command
or acquisition behavior is changed. Missing optional data are omitted.


Edit layout enables window title bars, movement, resizing and offline
placeholders for enabled panels. Disable Edit layout before broadcast to
lock the window geometry and hide the title bars; no placeholder is shown
in locked mode. Reset layout restores each panel's default rectangle the
next time it is displayed. Both modes hide graphics during managed replays.
OBS window capture and the Windows viewport decorations must be checked
on the target machine; no game injection or transparency is implemented.


Always on top (enabled by default) applies the native topmost viewport
flag to broadcast panels only, including in Edit layout mode. Disable
it to restore ordinary window stacking. Locked panels request no focus
on click or appearance. Topmost is a desktop-window feature; LMU should
use borderless/windowed mode rather than exclusive fullscreen. The
autonomous-only, stale-feed and replay visibility rules still apply.


Live / Replay is an optional fourth panel with its own persisted switch,
layout and topmost behavior. It is independent of Autonomous mode only,
so manual and automatic managed replays stay labelled even while
autopilots are suspended. DIRECTO requires fresh data and an idle/cooldown
manager; REPETICION follows confirmed replay activation; TRANSICION covers
the uncertain entry/return phases. This reads the existing ReplayManager
state only, without extra REST requests or changes to replay timing.
Replays initiated outside C-LMU are not independently detected by this panel.


The C-LMU broadcast graphics use an original endurance-TV-inspired dark navy
palette with red Hypercar, blue LMP2, violet LMP3, green LMGT3 and amber GTE.
Timing tower mode defaults to five per known class; optional overall, rotation
(12 seconds per class) and focused-class modes share the existing window title.
Class gaps are derived only from compatible explicit overall lap deficits and
same-lead-lap time gaps; unavailable/ambiguous gaps are omitted. Unknown class
rows are not assigned fictitious class rankings. On Camera adds team, vehicle,
class/overall position, class gap, laps, speed, pit stops, status and energy
(or fuel when no virtual-energy value exists). Optional missing data is omitted.
The race status and air-status use the same visual palette; no additional REST
requests, shared memory changes, or modifications to camera/replay logic.


Three independent optional event graphics share the same broadcast theme.
Battle for position compares adjacent class rivals involving the focused car,
only when a reliable same-lap interval is available (at most 2 seconds).
Fastest lap displays an observed new class best for eight seconds; the first
snapshot seeds records without announcing historical laps, and resets on
replay/disconnect/session changes. Pit stop displays the focused car while
reported in pit lane (not garage or retired), with pit count when available.
No service duration is inferred. All three are off by default, support Edit
layout placeholders, and respect the live/autonomous visibility rules.
They neither change camera selection nor trigger replay or incidents.


Broadcast layout estimates the tower minimum height from the number of
visible classes/rows, font and table padding. Long driver/team names
are clipped with ellipsis rather than expanding columns. At replay return,
the pre-return poll is excluded from live graphics; pending fastest-lap
alerts are cleared on session change, rollback and invalid/empty snapshots.
Use Rotate classes on short displays if the full tower exceeds screen space.


### Transparent broadcast background (Windows)

Overlays > Background opacity is a live slider (0–100%). No restart is
required to adjust it. 100% is the default. Each detached broadcast
viewport uses a premultiplied-alpha DirectComposition swap chain even
at 100%, with a normal opaque fallback if creation fails. The main control
window and other viewports retain the normal renderer. ImGui 1.91.8
forces the built-in background of viewport-owned windows to opaque;
broadcast mode bypasses it and explicitly draws the background with
the selected alpha. Text, header bands, dorsals and indicators remain
opaque. Edit layout stays opaque so windows remain visible and movable.
The menu reports active composition and fallback counts; a fallback is
painted opaque. Normal topmost/replay visibility rules apply.
Use LMU borderless/windowed mode; native transparency, GPU/driver support
and OBS capture need real Windows testing. No new game hooks or REST calls.

Automatic replay episode guard: a queued accident locks its participants
until two seconds of observed live running at >=30 km/h. Interrupted
sampling, replay transitions and manual reconnect do not clear the lock
or count toward recovery. Session/clock reset and slot identity changes
release it. A new participant in a grouped accident is still eligible.
This is an editorial gate only; incident detection and manual replays are
unchanged. A further single-car accident while the same car has not
recovered is intentionally not replayed automatically. Diagnostic event
auto_replay_suppressed / unrecovered_episode records the suppressed driver
ID in the value column (other columns describe the replay manager context).


### On Camera lower third

The focused-driver graphic is now a horizontal 1100 x 120 logical-pixel
bar at 100% scale, with a large number/name and two rows of metrics.
Its native window title (C-LMU | Focused driver) and existing position
are retained. Legacy portrait dimensions are replaced by the new size;
Reset On Camera position centers it near the bottom of the main monitor.
Edit layout allows free positioning; On Camera settings provides live
70–150% scale and an optional independent 0–100% background opacity
(inherit global by default). Both values are persisted. Edit layout
remains opaque and displays a clearly labelled placeholder when offline.
The font uses the existing Barlow Condensed Bold asset in a high-resolution
atlas. No changes to telemetry sources, camera commands, autonomous
selection, replay visibility or event handling.
