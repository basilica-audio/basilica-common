# Legacy preset corpus

Preset files that released Basilica Audio plugins shipped or wrote. `tests/LegacyCorpusTests.cpp` loads each one with the code in this repo.

Do not edit anything here except this file. `tools/legacy-preset-writer/generate_corpus.py` regenerates the rest.

## Layout

- `<plugin>/factory/<name>.<blob>.json`: a factory preset as it was at a release tag, one file per distinct git blob.
- `<plugin>/user/<tag>/<scenario>.basilicapreset`: a user preset written by that release's own `PresetManager`.
- `manifest.json`: provenance and expected values.

## manifest.json

`layouts` has one entry per distinct set of writer and parameter-layout sources, keyed `<plugin>@<first tag>`. It lists the tags covered, the source blobs, the parameter descriptors the test rebuilds a processor from, and `oldCodeConfig` (the legacy back-fill or schema migration that release applied).

`files` has one entry per preset file: path, kind, plugin, layout, tags, git blob SHA, SHA-256, where it came from, whether the releasing code accepted it, and `expected`, the plain parameter values that code applied on load. User files also carry `writtenValues`, the values set before saving.

## Known quirk of released code

`expected` records what a release did, including defects. Nave's releases save no `stateVersion`, so their schema migration resets `alignMode` to the first choice when it loads a preset Nave itself saved. The `nave/user` files record that.

## What it does not cover

The corpus records each release against its own parameter layout. Whether a plugin's current layout still maps an ID to the same range has to be tested in that plugin's repository.
