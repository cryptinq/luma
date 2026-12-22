---
paths:
  - "src/core/**"
  - "src/engine/**"
---
# Audio thread rules (SPEC 5.1)

- In `processBlock` and everything it calls: no allocation, no release, no lock, no file, no log, no exception.
- No `ValueTree`, `juce::String` or component from the audio thread. `src/core` and `src/engine` do not include JUCE.
- Wavetables, samples, impulse responses and analyses are prepared on a background thread, published by an atomic pointer exchange, and released away from the audio thread.
- The interface reads the engine through lock-free snapshots.
- Denormals off. Never a NaN nor an infinity at the output, even with extreme settings or a damaged state.
- 44.1 to 192 kHz, blocks of 1 to 8192 samples, changes on the fly. MIDI events are exact to the sample.
- Modulation steps are 16 samples long and sit on absolute time, never on the host's block. A render must not depend on the block size.
- `tests/` counts allocations made by the audio thread: any new code path must be covered there.
