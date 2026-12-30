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
- Event alignment is at control/audio-block granularity, not sample-accurate
  event scheduling. One-shot model clips retain their full duration even if the
  session is stopped early. Quantization, undo/redo, waveform cache, complete
  project persistence, native UI and device latency characterization remain.
- The Windows workflow builds actual Tracktion and runs model, pad DSP, and
  hosted audio tests. The hosted test sends generated non-musical PCM through
  the engine and verifies audition, loop, mute, recording and Studio save with
  no physical audio device. This is not a physical-device latency test.
