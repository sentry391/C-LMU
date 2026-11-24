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


### Hybrid sampling

REST standings and camera/replay commands retain their existing cadence.
HybridReader attempts a native SHM read at most every 20 ms on the application
thread, independent of whether a new REST response is due. Fresh matched
samples feed incident detection; the regular standings view may use a recent
SHM snapshot for display but does not re-emit one-shot impact flags.
The incident feed pauses without a matching native snapshot or when the
REST identity reference is older than one second. The 50 Hz target is not
a guarantee of simulator publication rate or UI-thread scheduling.
