# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
There are no releases yet. Consumers pin a full commit SHA.

## [Unreleased]

### Added

- `basilica::presets` INTERFACE target: `PresetManager`, `PresetBar` and `Localisation`, imported from the plugin repos. `PresetManager` is the apotheosis variant plus the options Nave and Crypta added, folded into `PresetManagerConfig` with defaults that reproduce the apotheosis behaviour: `migrateFromSchemaVersion`, `captureExtraFields`, `applyExtraFields`, `legacyParameterCutoffVersion`, `legacyParameterDefaults` and `renameKeepsWholeDocument`.
- `basilica::gui_common` INTERFACE target: `KeyboardSteps.h`, `PlateTypography.h` and `Flicker.h`, byte-identical to the copies in the plugin repos.
- Catch2 tests for the preset manager, its configuration options, the localisation table and the GUI headers, running against a minimal test `AudioProcessor`.
- Legacy preset corpus in `tests/data/legacy-presets` (factory presets of every plugin release, user presets written by every historical `PresetManager` variant) with a provenance manifest, and `tests/LegacyCorpusTests.cpp`, which loads every file and compares the applied values with those the releasing code applied.
- `tools/legacy-preset-writer`: harness that compiles a release's own `PresetManager` and parameter layout and regenerates the corpus.
- CI on macOS (Debug, Release, Debug with ASan and UBSan) and Windows (Release).

### Changed

- Saved presets always carry `stateVersion` (`PresetManagerConfig::stateVersion`, default 1), and `setSchemaMigrationCallback()` takes the current version. Without it a plugin's migration also ran on its own newly saved presets, as in Nave's releases. A rename keeps the original file's `stateVersion`, or none.
