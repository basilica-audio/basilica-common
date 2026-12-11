# basilica-common

Code shared by the Basilica Audio plugins (JUCE 8, CMake, C++20): the preset system, the preset-bar string localisation, and three small GUI headers.

| Target | Contents | Namespace | JUCE modules the consumer links |
|---|---|---|---|
| `basilica::presets` | `presets/PresetManager.{h,cpp}`, `presets/PresetBar.{h,cpp}`, `presets/Localisation.{h,cpp}` | `basilica::presets` | `juce_audio_processors`, `juce_gui_basics` |
| `basilica::gui_common` | `gui/KeyboardSteps.h`, `gui/PlateTypography.h`, `gui/Flicker.h` | `basilica::gui` | `juce_gui_basics` (`juce_core` for `Flicker.h`) |

Both targets are CMake INTERFACE targets. They hand the consuming target its source files and the include directory `src/`, so the code is compiled inside the consumer with the consumer's own JUCE modules and compile definitions. There is no static library and this repo never fetches JUCE when it is consumed.

## Use from a plugin

Pin a full commit SHA, not a tag or a branch:

```cmake
CPMAddPackage(
    NAME basilica_common
    GITHUB_REPOSITORY basilica-audio/basilica-common
    GIT_TAG <full 40-character commit SHA>
)

target_link_libraries(SharedCode INTERFACE basilica::presets basilica::gui_common)
```

`SharedCode` stands for whichever target compiles the plugin sources (the Pamplejuce pattern). The consumer still links `juce::juce_audio_processors` and `juce::juce_gui_basics` itself. Includes keep the path shape the plugins already use:

```cpp
#include "presets/PresetManager.h"
#include "gui/KeyboardSteps.h"
```

A plugin that still has its own `src/presets/` or `src/gui/KeyboardSteps.h` must delete them when it switches, or the include path finds two files with one name.

## PresetManager configuration

`PresetManagerConfig` holds the plugin identity (`pluginId`, `pluginName`, `manufacturerName`, `pluginVersion`) plus options that are all off by default. A config that sets only the identity behaves like the preset system in apotheosis, firmament, lancet, miserere, overture, requiem, seraph, silentium, tenebrae and triptych (aureate differs from those in comments only), with one addition: saved presets also carry `stateVersion`, which those releases ignore.

| Option | Default | Used by |
|---|---|---|
| `legacyManufacturerName` | empty (no migration) | all plugins since the vendor rename: copies presets from the old `Yves Vogl` folder |
| `stateVersion` | 1 | written into every saved preset; nave: 2 |
| `migrateFromSchemaVersion` / `setSchemaMigrationCallback()` | none | nave: pins `alignMode` for presets declaring `stateVersion` below 2 |
| `captureExtraFields`, `applyExtraFields` / `setExtraFieldCallbacks()` | none | nave, crypta: the optional `ir` object |
| `legacyParameterCutoffVersion`, `legacyParameterDefaults` | empty (no back-fill) | crypta: pins the three engine selectors for presets older than 0.3.0 |
| `renameKeepsWholeDocument` | `false` (rebuild the document) | nave, crypta: `true` |

The on-disk format tag stays `basilica-preset-1`. Unknown top-level keys and unknown parameter ids are ignored on load.

## Build and test

Requires CMake 3.24 or newer and a C++20 compiler. Configuring the repo as the top-level project fetches JUCE 8.0.18-security and Catch2 v3.16.1 through CPM and defines the `Tests` target:

```sh
export CPM_SOURCE_CACHE="$HOME/.cache/CPM"   # optional, shares downloads between checkouts
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target Tests
ctest --test-dir build --output-on-failure
```

The tests use a minimal `AudioProcessor` that owns an `AudioProcessorValueTreeState` (`tests/support/TestProcessor.h`). They cover the preset manager, its configuration options, the localisation table, the three GUI headers, and the backward-compatibility check against the corpus described below.

## Legacy preset corpus

`tests/data/legacy-presets/` holds preset files that released plugins wrote or shipped: every factory preset at every `v*` tag of the 13 plugins, and user presets written by the preset manager of each release. `manifest.json` records where each file came from and the parameter values the releasing code applied when it loaded the file. `tests/LegacyCorpusTests.cpp` loads every file with the code in this repo and compares. The corpus is regenerated with `tools/legacy-preset-writer/`; see its README.

## Layout

```
src/presets/   PresetManager, PresetBar, Localisation
src/gui/       KeyboardSteps.h, PlateTypography.h, Flicker.h
tests/         Catch2 tests, tests/support, tests/data
tools/         legacy-preset-writer: corpus generator, not part of the build
cmake/         CPM.cmake 0.43.2
```

## License

AGPL-3.0, see `LICENSE`.
