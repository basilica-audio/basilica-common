# basilica-common

Shared code of the Basilica Audio plugin suite (13 JUCE 8 plugins), consumed through CPM pinned to a full commit SHA. AGPL-3.0, C++20, CMake 3.24 or newer.

## What lives here

- `src/presets/`: `PresetManager`, `PresetBar`, `Localisation` (namespace `basilica::presets`), exposed as the INTERFACE target `basilica::presets`.
- `src/gui/`: `KeyboardSteps.h`, `PlateTypography.h`, `Flicker.h` (namespace `basilica::gui`), exposed as `basilica::gui_common`.
- `tests/`: Catch2 tests, a minimal test `AudioProcessor` in `tests/support/`, and the legacy preset corpus in `tests/data/legacy-presets/`.
- `tools/legacy-preset-writer/`: corpus generator. Not part of the build.

## Build and test

```sh
export CPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target Tests
ctest --test-dir build --output-on-failure
```

## Rules

- No sound or visual change. A change to `PresetManager` must keep every existing consumer's behaviour bit for bit unless the change is the point of the PR and says so.
- Every option on `PresetManagerConfig` defaults to the apotheosis behaviour. A new option defaults to off.
- The sources are compiled inside the consumer's target. Do not add a STATIC library that links JUCE modules, and do not call `CPMAddPackage(JUCE)` unless this repo is the top-level project.
- The preset file format tag stays `basilica-preset-1`. New keys are optional, unknown keys are ignored on load.
- Files in `tests/data/legacy-presets/` are golden data. Do not edit them by hand. Regenerate them with `tools/legacy-preset-writer/generate_corpus.py` and explain the diff in the PR.
- Pin GitHub Actions by commit SHA, as the plugin repos do.
- Real-time rules apply to anything a plugin calls from `processBlock`. Nothing in this repo is called from the audio thread; `PresetManager` is message-thread-only except for the single atomic store in `parameterChanged()`.
- Conventional Commits in English. Work on a branch and open a PR; never commit to `main`.
