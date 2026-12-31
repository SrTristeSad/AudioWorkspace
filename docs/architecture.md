# Architecture and status

- `aw::Project`: shared document model (stable IDs, pads, tracks, clips, gain,
  mute, tempo and recording events). No fixed number of pads.
- `aw::TracktionSession`: adapter to the pinned, unmodified upstream engine.
  Studio loads multitrack edits; clip, track and master controls map to Tracktion.
- `preparePerformance` decodes user samples before playback and attaches one
  internal Tracktion plugin to each pad's own track, before track volume/mute.
  The existing backing and recorded tracks are part of the same edit.
- `pressPad` and `releasePad` enqueue real-time commands; previews work without
  recording. `PadVoicePlayer` mixes samples without allocation, disk access or
  locks in its callback. It handles one-shot overlap, toggle loops and hold
  release, with linear sample-rate conversion. Each pad has 16 simultaneous
  one-shot voices and a bounded SPSC command queue; individual samples are
  preloaded (maximum 32 Mi frames each). Those are implementation limits, not
  a pad-count limit.
- `beginPerformance` / `finishPerformance` coordinate recording and playback
  using the Tracktion transport. Recorded events become clips on independent
  pad tracks. For Studio, call `loadProject` with the same model after finishing;
  transient live plugins are not saved into the studio edit.
- Session and project APIs are for the control/message thread. Source or mode
  changes and structural edits require re-preparation. Pad gain is read on
  triggering; track and master gain are live. Muted tracks keep processing so
  voice position and queued events do not freeze.
- The beat grid supports off, bar (4/4), quarter, eighth and sixteenth notes.
  One-shots and loop toggles can be queued to the next grid boundary during
  playback/recording; hold pads and stopped previews remain immediate.
  Opposite loop toggles on the same boundary cancel. Stop, seek, reprepare and
  grid changes cancel pending launches. BPM changes use the session API while
  stopped (constant tempo). Tempo sync aligns launch times, not sample lengths.
- The native Tracktion click track provides the metronome and gain (0.2–1.0).
  It is a monitoring aid, not an additional recorded pad or clip.
- Quantized recorded clips align to grid timestamps. Audio launches are
  dispatched by the message-thread timer (5 ms requested interval) or before
  each hosted audio block; this is not sample-accurate or a hard latency bound.
  The pending queue holds 1024 launches, independent of the pad count.
  One-shot clips retain full duration even on early stop. Undo/redo, waveform
  cache, native UI, tempo-following loops and physical-device
  latency characterization remain.
- Each track stores an ordered, non-destructive chain of native Tracktion
  effects with stable IDs: four-band EQ (frequency/gain/Q), compressor
  (threshold/ratio/attack/release/makeup), reverb (room/damping/mix/width),
  delay (time/feedback/mix) and pitch shift (semitones, SoundTouch).
  Effect chains precede track volume; live pads are inserted before effects.
  Effects are independent across tracks, can be bypassed, and are saved in
  native Studio edits. Model add/remove/reorder operations require reloading
  the stopped arrangement; existing parameter and bypass controls use
  `setTrackEffect` to update the model and native plugin together.
  Delay time changes require rebuilding so increasing delay length does not
  allocate in the audio callback. Full project metadata persistence and UI
  controls remain future work. Pitch shifting may introduce algorithm latency.
- Studio clips support non-destructive edge trims (including extension back
  into the imported source range), splits, cross-track moves, duplicates,
  deletion, independent gain/pan and fade-in/out. Splits of loop clips retain
  their playback phase. Speed is 0.25–4x; source time stays fixed while
  duration and fades scale, with optional SoundTouch pitch preservation.
  Fades are shortened/restarted at new edges rather than retaining the exact
  pre-cut envelope when cutting inside a fade. Source files are never rewritten.
  Structural clip changes are applied on reloading the stopped arrangement,
  not yet through live UI gestures. The adapter checks native clip geometry
  (speed, offset, duration and start), including conversion from source seconds
  to playback seconds. Native edit save retains the resulting clip settings.
- The editable project format (.awproj, version 1) stores IDs, BPM, master
  gain, pad metadata, track gain/mute, clip geometry, speeds/fades/pan and
  ordered effect settings. Original audio is referenced by absolute UTF-8
  paths, not embedded. Loading validates checksums, numeric ranges, IDs and
  bidirectional pad/track links before replacing a document. Missing audio
  can still be inspected in the model; playback requires the source.
- Manual and recovery writes use a sibling temporary file, file flush and
  same-volume atomic replacement (Windows MoveFileEx / POSIX rename).
  Recovery is stored separately as .awproj.autosave. The application must
  offer recovery/discard before enabling autosave for an existing recovery.
  Single-writer document usage is expected; no guarantee against faulty
  storage or simultaneous writers.
- ProjectHistory groups edits with begin/commit/cancel, including a whole
  performance recording; undo/redo restores metadata snapshots (32 steps
  by default, configurable to 256). Audio buffers are not copied. Reload
  the stopped engine arrangement after history restores. History itself is
  session-only, not persisted. ProjectAutosave checks for changes every 30s
  by default. TracktionSession enables its independent message-thread
  timer on request; the caller must keep the project alive. Active
  recordings recover in-progress loop/hold lengths at the transport clock
  without stopping the recording. Pending future pad launches are not saved.
  Native UI and session-only metronome/quantization
  preferences are not part of the format yet.
- The Windows workflow builds actual Tracktion and runs model, pad DSP, beat grid and
  hosted audio tests. The hosted test sends generated non-musical PCM through
  the engine and verifies audition, loop, mute, recording, Studio save, quantization, effects and click-track
  output with no physical audio device. This is not a physical-device latency test.
- Media inspection exposes decoded duration, sample rate, channels and bit
  depth. Import uses decoded duration and the source filename. ProjectMedia
  lists missing sources and replaces every matching pad/clip reference
  transactionally after validating the replacement duration. Sources remain
  external; relinking does not copy files. Reload the stopped arrangement
  after import or relinking.
- Source waveform generation uses bounded chunked decoding with signed
  min/max peaks across channels (up to 8192 bins), and a 16-entry cache keyed
  by normalized path, file size, modification time and bin count. It is
  synchronous, not suitable for the real-time callback; peaks do not include
  clip fades, time stretching or effects. The eventual UI can schedule
  inspection separately from the audio callback.
- Studio export uses Tracktion's offline renderer with track effects, clip
  settings and master volume. WAV/FLAC support 16/24-bit PCM, 44.1/48/96 kHz,
  mono/stereo, optional peak normalization to -1 dBFS and a fixed 0–30 second
  tail. Load the current arrangement and stop playback first. A temporary
  render is checked before copying to a new destination (no overwrite).
  Final copy is not crash-atomic; a failed storage write can leave an
  incomplete destination. Export is synchronous and has no cancellation UI.
  The hosted test checks actual WAV/FLAC metadata and non-silent WAV output.
