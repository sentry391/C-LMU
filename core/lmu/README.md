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
SHM polls target 20 ms; GUI/camera/autopilot publishes are capped at 100 ms.
These limits are not guarantees of actual cadence: REST calls still run on
the application thread. If SHM is unavailable, the hybrid mode retries
initial attachment; after a stale feed the last UI view is retained and
driver commands are withheld. To deliberately use REST classification
without native detection, set data_source to "rest_only" and restart.
This avoids silently switching the ID namespace mid-session.
