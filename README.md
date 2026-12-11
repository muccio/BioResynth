# BioResynth

Cross-platform C++20 bioacoustic analysis & 8-voice polyphonic resynthesis instrument built with **JUCE 8** and **CMake >= 3.22** (zero external third-party libraries beyond JUCE).

- **macOS Universal (`arm64` + `x86_64`)**: VST3, Audio Unit (AU), Standalone
- **Windows (`x64`)**: VST3, Standalone
- **Manuale Utente Completo (Italiano)**: [**MANUAL.md**](./MANUAL.md)
- **Download Binaries**: [**GitHub Releases**](https://github.com/muccio/BioResynth/releases)

## Quick Start

1. **Analyze a Sound**: Click **Load File** (or drag-and-drop any `.wav`, `.aiff`, `.flac` onto the center display), or route audio into the **Sidechain / Microphone** and click **Capture 3s**.
2. **Play Chromatically (C3 = 1:1 Original Pitch)**:
   - **C3 (MIDI Note 60, highlighted as `C3*`)** plays the resynthesized model at its exact original analyzed fundamental pitch ($f_0$), pulse rate, and phrase contour (with `Body Size` and `Temperature` at `0.50`).
   - Play **8-voice polyphonic chords & melodies** via any **MIDI controller / DAW Piano Roll**, your **computer QWERTY keyboard** (`A W S E D F T G Y H U J K` starting at C3), the **built-in on-screen keyboard**, or click **Play C3**.
   - Optional **Auto-Trig** mode generates probabilistic autonomous bioacoustic calls.

## Build Commands

### macOS (Universal `arm64;x86_64` — VST3, AU, Standalone)
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release --parallel
```

### Windows (`x64` — VST3, Standalone)
```powershell
cmake -B build -A x64
cmake --build build --config Release --parallel
```
