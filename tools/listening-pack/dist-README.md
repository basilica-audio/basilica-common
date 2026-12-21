# Basilica dist

Local Release builds of current `main` for listening. Not a release, not signed or notarised, not a repository.

- `bash install.sh` backs up the installed bundles to `backups/<timestamp>/`, then installs `VST3/` and `Components/`.
- Restore with one line: `bash restore.sh` (newest backup) or `bash restore.sh backups/<timestamp>`.
- `listening-packs/index.html` compares the installed builds with these.

| Plug-in | Version | New build (main) | Assumed commit of the installed build |
|---|---|---|---|
| Tenebrae | 0.5.0 | `aab23fd` | `29c5944` |
| Nave | 0.5.0 | `737e3a0` | `31a2cae` |
| Overture | 0.5.0 | `864007e` | `d2d7450` |

The installed bundles also report 0.5.0; their commit is inferred from their file date (13 Dec, 03:54-03:59),
and is only used to pick the "old" factory preset values.

Rebuild: fresh clones in an empty folder, set `COPY_PLUGIN_AFTER_BUILD FALSE` in each, then
`tools/build.sh <folder> tenebrae nave overture` and `python3 tools/make_pack.py <folder>`.
