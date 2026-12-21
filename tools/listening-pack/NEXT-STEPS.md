# Listening pack: where it stands (paused 2026-12-21)

Done: scripts (build.sh, render.sh, make_pack.py, render/ harness source, install.sh, restore.sh, dist-README.md) in this folder; copies live in Audio/dist/ (tools/, install.sh, restore.sh, README.md).
Nothing built, rendered or downloaded yet. The harness has never been compiled.

Next, in order (after RESUME and LOCAL OK for builds/renders):
1. Fresh clones (empty folder) of tenebrae, nave, overture; set `COPY_PLUGIN_AFTER_BUILD FALSE` in each CMakeLists (a build must never copy into ~/Library). Scratch clones from today, already edited: /private/tmp/claude-501/s/395616373138/scratchpad/distsrc.CUD0 (aab23fd / 737e3a0 / 864007e).
2. New builds: `bash tools/build.sh <folder> tenebrae nave overture` (local, load < 10, one build at a time), or CI macOS artefacts of main runs: Tenebrae run 49541171017 and Overture 49857417506 (54 / 148 MB); Nave's run for 737e3a0 was still running. Downloading needs Yves' yes: asked, no answer yet.
3. Build the render tool (build.sh does it last); fix compile errors in render/main.cpp (the JUCE 8.0.18 AudioFormatWriterOptions API is the likely spot).
4. Smoke test one plug-in (Tenebrae Default, old vs new); check that the state patch changes the output and that Nave's `irFilePath` / `irFilePathB` attributes are the real property names (see nave/src ParamIDs).
5. `bash tools/render.sh <folder>` writes listening-packs/index.html; the page must say where an old bundle could not be loaded.
6. Report the index.html path to the coordinator.
Never run install.sh; never write into ~/Library/Audio/Plug-Ins.
Note: a hook refused writing a note into Audio/dist (not a git repo), so this note lives here.
