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
  cache, complete persistence, native UI, tempo-following loops and physical-device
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
- The Windows workflow builds actual Tracktion and runs model, pad DSP, beat grid and
  hosted audio tests. The hosted test sends generated non-musical PCM through
  the engine and verifies audition, loop, mute, recording, Studio save, quantization, effects and click-track
  output with no physical audio device. This is not a physical-device latency test.
