# Changelog

## 1.7.1 — 2026-12-17

- Fixed `DISABLE FADE-IN / FADE-OUT (0 MS)` resetting in new plugin instances, after saving/reopening DAW projects, or when multiple instances are open simultaneously
- Prevented programmatic/host updates in Options from overwriting the saved global fade preference

## 1.7.0 — 2026-12-13

- Optional `DISABLE FADE-IN / FADE-OUT (0 MS)` setting in Options to hard-bypass slot fades and preserve full sample transients
- Per-slot `PAN` (`L100..C..R100`) and `REV` (reverse playback) controls
- Master stereo peak meter with clip indicator and optional `MASTER SOFT CLIPPER`
- `DRAG WAV` directly to DAW and `QUICK EXPORT` enabled in VST3/AU as well as Standalone
- In-plugin `Trigger` button (`Spacebar` shortcut) for instant auditioning
- Multi-step `<<` / `>>` DICE history (up to 32 steps) and optional `DICE SEARCH SUBFOLDERS`
- Temporary fade duration/curve readout badge while adjusting fades with mouse wheel
- DSP and performance improvements: band-limited multi-cutoff Lanczos resampling for pitch-up anti-aliasing, click-free voice stealing, smoothed Master Volume, fast fade math skipping `pow()` outside fade regions, heap-allocated lazy-cleared Glitch buffers, and dirty-tracked UI repaints
- Bug fixes: Windows backslash path handling in SQLite sample database queries, safe async file chooser pointers in the sample browser, null-data guard in voice rendering, consistent `.ogg` support, and macOS Universal `.pkg` installer post-install quarantine removal

## 1.6.1 — 2026-12-05

- MIDI notes and Burst repeats now render at their exact sample positions instead of block boundaries
- Sample decoding, buffer replacement and audition run outside the audio thread; replacing a sample no longer drops audio from the other layers
- Missing or empty sample paths restore as Missing/empty instead of replaying the previous project's audio, with a click-to-locate action
- Quick Export uses the same engine as playback, runs asynchronously, can be cancelled and never deletes an existing file before a successful render
- Band-limited resampling keeps fractional playback positions for slots and audition
- Rescanning the sample library commits atomically; cancelling a scan keeps the previous index
- Sample search runs off the message thread with debounce and literal wildcard matching
- VST3 bundles now include moduleinfo.json so hosts and pluginval detect the plug-in
- Automated CTest suite and macOS/Windows validation workflows including pluginval and auval

## 1.5.3 — 2026-07-27

- Per-slot Mute and Solo controls for faster layer balancing
- DICE and PTE now randomize Fade End along with volume, pitch, start and shift
- New Random FADE depth control in the RANDOM AMOUNT section
- Uniform sample randomization without immediate file repeats
- Each slot remembers its own sample folder for DICE and empty-slot loading
- Expanded Mute and Solo labels plus a compact action-button layout
- Master ADSR controls for the final output amplitude envelope
- End markers now remain hard playback limits during long Master Release and PTE variation
- Release VST3 builds install automatically to `/Library/Audio/Plug-Ins/VST3/`

## 1.5.2 — 2026-07-15

- MIDI-mappable host trigger parameters for DICE, SAMPLES, PARAMS, and every slot DICE action
- Immediate voice, Burst, delayed-trigger, and glitch-tail reset on DAW transport changes
- Pitch knobs now reset exactly to 0 st on double-click
- New cyan six-pip die icon for the standalone application
- Separate native Apple Silicon and Intel x86_64 macOS builds

## 1.5.1 — 2026-07-14

- Standalone-only Quick Export with WAV/AIFF format, destination folder, and filename template settings
- Updated BTC and ETH donation addresses in the About window and README
- Added the official [sampledicer.pro](https://sampledicer.pro/) link to the About window

## 1.5.0 — 2026-07-13

- Optional Glitch Mode with per-note inverted colour flashes and regenerated Zalgo text
- Glitch waveform artefacts with randomized delay, stutter, crackle, and sample-hold processing
- Random Round Robin mode that triggers one loaded slot and prevents immediate slot repeats
- Whole-semitone Pitch control by default with Shift-modified 0.1-semitone precision
- Real-time-safe fixed audio buffers, atomic mode parameters, and audio-engine random generation

## 1.4.0 — 2026-07-13

- Options panel with persistent 60%, 100%, 120%, 150%, and 200% interface scale presets
- Twenty persistent colour schemes, including dark and light themes
- Real-time-safe master volume control
- Visual fade-in and fade-out curves with Option/Alt + mouse-wheel curve shaping
- Draggable Start–End waveform ranges that preserve their length and contract at waveform edges
- Mouse-wheel slot volume control from the selected waveform range
- Waveform amplitude display linked to each slot's volume
- Per-slot random sample buttons with animated dice faces
- Per-slot clear buttons
- Theme-aware About and Options panels

## 1.3.0 — 2026-07-13

- Smooth proportional interface resizing from 65% to 200%
- Centred, non-stretching layout when a host requests a non-proportional window size
- Hover highlighting and pointer feedback for Start and Fade markers
- Separate selection of overlapping Start and Fade markers from the waveform's upper and lower halves
- Once-daily background check for newer GitHub releases with an in-plug-in notification
- Centred cryptocurrency donation details in the About window

## 1.2.0 — 2026-07-13

- Start and fade-end markers can no longer cross
- Adjustable fade duration by scrolling over the fade area in the waveform
- Visual fade envelope with duration feedback on every waveform
- Optional KEY chromatic MIDI keytracking relative to note 60
- Donate link and BTC, ETH, and USDT ERC20 details in the About window

## 1.1.0 — 2026-07-12

- Smooth 60 Hz waveform playheads
- Draggable start markers synchronized with plug-in parameters
- Visual waveform shift and draggable fade-end markers with click-free tail trimming
- Per-slot LOCK controls
- Per-trigger parameter randomisation (PTE)
- BACK recall for the previous generated combination
- Real-time-safe trigger snapshots, cached atomic parameter pointers, and a dedicated audio RNG
- Automated Windows x64 VST3 release build

## 1.0.0 — 2026-07-12

- Four sample slots with drag-and-drop and folder navigation
- Waveform display and per-slot volume, pitch, start and shift controls
- Controlled sample and parameter randomisation with DICE
- 1–16 voice polyphony
- Hold-to-repeat Burst mode with adjustable rate
- Persistent last-used sample folder
- VST3, Audio Unit and standalone macOS formats
