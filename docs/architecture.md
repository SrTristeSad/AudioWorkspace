# Architecture and initial status

- `aw::Project`: neutral, shared document model (IDs, pads, tracks, clips, gains,
  mute, tempo, recording events). Pads have no hardcoded count.
- `aw::TracktionSession`: concrete adapter to the upstream engine. Builds a
  stopped multitrack Edit from the model; maps IDs to Tracktion objects; connects
  transport and gain/mute controls; saves the generated Tracktion edit.
- Future UI: Performance and Studio use the same Project, not independent files.
  Performance records trigger events against one transport clock. The backing
  track is independent, and each pad owns a separate track.
- A live preview path for taps, hold/loop playback and sample-accurate transport
  synchronization is not implemented yet. The current event recorder is a
  control-thread model, not a real-time sound generator.
- Editing through this model currently requires rebuilding the stopped engine
  arrangement; live structural edits, undo/redo, DSP chains, automation, project
  persistence including pad metadata, waveform cache, and native UI remain.
- The probe accepts an existing user-provided sound file; no music assets are
  provided. It writes a Tracktion edit rather than a complete application project.
- A Windows GitHub Actions definition is included, but no workflow run is
  claimed before the repository is created and pushed.

## Validation at this snapshot

- GCC 14: project model built with C++20; all unit assertions passed; CTest 1/1.
- Tracktion Engine 3.5.0 and the exact JUCE gitlink revision were retrieved
  over HTTPS. Both source trees were left unchanged.
- The adapter and probe passed a C++20 syntax/API check against the real
  Tracktion and JUCE headers (not just a mock interface).
- Full Linux link/run was blocked by missing system development packages
  (JUCE's juceaide could not find ft2build.h among other dependencies).
  Windows build and runtime have not been tested yet.
