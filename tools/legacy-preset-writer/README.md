# legacy-preset-writer

Generates the golden corpus in `tests/data/legacy-presets/`. It is a tool, not part of the basilica-common build, and nothing here is shipped to plugins.

## What it does

For every `v*` tag of the 13 plugin repositories that contains `src/presets/PresetManager.cpp`:

1. Reads the tag's `src/presets/PresetManager.{h,cpp}`, `src/params/*` and every file those include with `"quoted"` includes, using `git ls-tree` and `git show`. The repositories are never checked out or modified.
2. Groups tags whose writer and layout sources are byte-identical. One group is one harness executable, named `<repo>@<first tag of the group>` in the manifest.
3. Builds `main.cpp` together with the group's own, unmodified `PresetManager.cpp` and `ParameterLayout.cpp` against JUCE 8.0.14 (the version the releases were built with). `main.cpp` builds a processor with that layout, drives the historical `PresetManager::saveUserPreset()` through fixed parameter scenarios (defaults, minimum, maximum, midpoint, three seeded pseudo-random sets), loads every file back with the historical `loadPreset()` and records the plain values it ends up with. It also imports the group's factory preset files through the historical `importPresetFile()` and records those values.
4. Copies every distinct factory preset JSON (deduplicated by git blob SHA) out of its first tag.
5. Writes `manifest.json`: per file the repo, tags, source path or generator, git blob SHA of the file, SHA-256, the writer blob SHA, the layout key and the expected values; per layout key the parameter descriptors the test rebuilds a processor from.

Features of a historical writer that live in the plugin and not in `PresetManager` are reproduced where the tag allows it: Crypta's legacy back-fill table (v0.3.0 and later), Nave's schema-migration callback (a stand-in for `IrState::migrateParametersIfNeeded`), and the real `IrReference.cpp` of Crypta v0.4.1 for one user preset carrying an `ir` object. Both are recorded as `oldCodeConfig` of the layout key so the test configures the shared `PresetManager` the same way.

## Running it

```sh
python3 -I tools/legacy-preset-writer/generate_corpus.py \
    --repos-root /path/to/Audio \
    --work-dir /path/to/scratch/common-harness \
    --out tests/data/legacy-presets
```

Requirements: CMake 3.27 or newer, Ninja, a C++20 compiler, `CPM_SOURCE_CACHE` populated with JUCE 8.0.14 or network access. The script extracts every group, then configures and builds once: the JUCE modules are compiled a single time into a static library and each group's executable adds only its own three translation units. It waits while `vm.loadavg` is above 24 before configuring and before building.

The work directory holds the extracted sources, the build and the raw harness output, and is not committed. Only the corpus files and `manifest.json` are.

## Limits

- The corpus records what each release did with its own layout. It does not say whether a plugin's current layout maps the same ids to the same ranges; that check belongs to each plugin's migration.
- A parameter whose mapping is is none of a power skew, `mapToLog10` or a power taper (`start + span * n^e`) stops the run: the test could not rebuild it.
- Files written by tags before v0.2.0 do not exist: no plugin had the preset system before then.
