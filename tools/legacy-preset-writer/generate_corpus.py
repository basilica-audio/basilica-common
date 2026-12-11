#!/usr/bin/env python3
"""Regenerates tests/data/legacy-presets from the release tags of the 13 plugins.

The corpus has two halves.

  factory   every presets/factory/*.json that exists at any v* tag of any plugin,
            deduplicated by git blob SHA, copied byte for byte out of the tag.
  user      the files written by the OLD PresetManager::saveUserPreset() of each
            release, produced by compiling that release's own, unmodified
            src/presets/PresetManager.{h,cpp} and src/params/ParameterLayout.cpp
            into the harness in this directory and running it.

For every file the harness also records the plain parameter values the OLD code
applies when it loads the file back; those are the "expected" values the
backward-compatibility test asserts against. Tags whose writer and parameter
layout sources are byte-identical share one harness run (one "layout key").

The plugin repositories are only read (git ls-tree / show / tag). Nothing is
checked out. Build output goes to --work-dir, never into a repository.

    python3 -I generate_corpus.py \\
        --repos-root /path/to/Audio --work-dir /path/to/scratch \\
        --out ../../tests/data/legacy-presets
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPOS = ["apotheosis", "aureate", "crypta", "firmament", "lancet", "miserere", "nave",
         "overture", "requiem", "seraph", "silentium", "tenebrae", "triptych"]

# Crypta's production wiring of the legacy back-fill (PluginProcessor.cpp,
# makeConfig(), identical at v0.3.0, v0.3.1, v0.4.0 and v0.4.1).
CRYPTA_LEGACY_CUTOFF = "0.3.0"
CRYPTA_LEGACY_DEFAULTS = {"driveEngine": 0.0, "lowCompDetector": 0.0, "gateMode": 0.0}

LOAD_LIMIT = 24.0
LOAD_WAIT_SECONDS = 120


def version_key(tag: str):
    return tuple(int(part) for part in tag.lstrip("v").split("."))


class Repo:
    """Read-only access to one plugin repository."""

    READ_ONLY = {"ls-tree", "show", "tag", "rev-parse", "cat-file"}

    def __init__(self, root: Path, name: str):
        self.name = name
        self.path = root / name

    def git(self, *args: str, check: bool = True) -> bytes:
        assert args[0] in self.READ_ONLY, f"refusing non read-only git command {args[0]}"
        result = subprocess.run(["git", "-C", str(self.path), *args], capture_output=True)
        if check and result.returncode != 0:
            raise RuntimeError(f"git {' '.join(args)} failed in {self.path}: {result.stderr.decode()}")
        return result.stdout if result.returncode == 0 else b""

    def tags(self):
        names = self.git("tag", "-l", "v*").decode().split()
        return sorted(names, key=version_key)

    def blob_of(self, tag: str, path: str):
        out = self.git("ls-tree", tag, "--", path, check=False).decode().strip()
        return out.split()[2] if out else None

    def show(self, tag: str, path: str) -> bytes:
        return self.git("show", f"{tag}:{path}")

    def list_dir(self, tag: str, directory: str):
        """[(path, blob)] of the files directly under `directory` at `tag`."""
        out = self.git("ls-tree", "-r", tag, "--", directory, check=False).decode().splitlines()
        entries = []
        for line in out:
            meta, path = line.split("\t", 1)
            entries.append((path, meta.split()[2]))
        return entries


INCLUDE_RE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)


def include_closure(repo: Repo, tag: str, roots):
    """Every src/ file the given roots include with "quoted" includes."""
    seen = {}
    pending = list(roots)
    while pending:
        path = pending.pop()
        if path in seen:
            continue
        data = repo.show(tag, path)
        seen[path] = data
        base = os.path.dirname(path)
        for include in INCLUDE_RE.findall(data.decode("utf-8", "replace")):
            candidates = [os.path.normpath(os.path.join(base, include)),
                          os.path.normpath(os.path.join("src", include))]
            resolved = next((c for c in candidates if repo.blob_of(tag, c)), None)
            if resolved is None:
                raise RuntimeError(f"{repo.name}@{tag}: {path} includes \"{include}\" which is not in the tag")
            pending.append(resolved)
    return seen


def wait_for_low_load():
    while True:
        load = float(subprocess.run(["sysctl", "-n", "vm.loadavg"], capture_output=True, text=True)
                     .stdout.strip("{} \n").split()[0])
        if load <= LOAD_LIMIT:
            return load
        print(f"  load average {load:.1f} > {LOAD_LIMIT:.0f}, waiting {LOAD_WAIT_SECONDS}s", flush=True)
        time.sleep(LOAD_WAIT_SECONDS)


def run(cmd, **kwargs):
    print("  $", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], check=True, **kwargs)


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def git_blob_sha1(data: bytes) -> str:
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def layout_namespace(layout_header: bytes) -> str:
    match = re.search(r"^namespace\s+(\w+)", layout_header.decode(), re.MULTILINE)
    if not match:
        raise RuntimeError("no namespace found in ParameterLayout.h")
    return match.group(1)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--repos-root", type=Path, required=True)
    parser.add_argument("--work-dir", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--cpm-cache", type=Path, default=Path.home() / ".cache" / "CPM")
    parser.add_argument("--juce-tag", default="8.0.14")
    parser.add_argument("--only", nargs="*", help="restrict to these repos (debugging)")
    args = parser.parse_args()

    harness_dir = Path(__file__).resolve().parent
    cpm_file = harness_dir.parent.parent / "cmake" / "CPM.cmake"
    work = args.work_dir
    work.mkdir(parents=True, exist_ok=True)
    env = {**os.environ, "CPM_SOURCE_CACHE": str(args.cpm_cache)}

    repos = [Repo(args.repos_root, name) for name in REPOS if not args.only or name in args.only]

    # ---- pass 1: what exists at every tag --------------------------------------------------
    groups = {}          # key -> group dict
    tag_to_group = {}    # (repo, tag) -> key
    factory_files = {}   # (repo, blob) -> dict

    for repo in repos:
        for tag in repo.tags():
            writer_blob = repo.blob_of(tag, "src/presets/PresetManager.cpp")
            if writer_blob is None:
                continue  # before the preset system existed

            header_blob = repo.blob_of(tag, "src/presets/PresetManager.h")
            layout_files = [p for p, _ in repo.list_dir(tag, "src/params")]
            roots = [p for p in layout_files if p.endswith((".cpp", ".h"))]
            roots += [p for p, _ in repo.list_dir(tag, "src/presets")
                      if os.path.basename(p) in ("PresetManager.h", "PresetManager.cpp", "IrReference.h", "IrReference.cpp")]
            closure = include_closure(repo, tag, roots)
            closure_blobs = tuple(sorted((p, git_blob_sha1(d)) for p, d in closure.items()))
            key = (repo.name, writer_blob, closure_blobs)

            if key not in groups:
                layout_header = closure["src/params/ParameterLayout.h"]
                groups[key] = {
                    "repo": repo.name,
                    "tag": tag,
                    "tags": [],
                    "writer_blob": writer_blob,
                    "header_blob": header_blob,
                    "layout_blob": repo.blob_of(tag, "src/params/ParameterLayout.cpp"),
                    "ids_blob": repo.blob_of(tag, "src/params/ParameterIds.h"),
                    "namespace": layout_namespace(layout_header),
                    "files": closure,
                    "factory": [],
                }
            groups[key]["tags"].append(tag)
            tag_to_group[(repo.name, tag)] = key

            for path, blob in repo.list_dir(tag, "presets/factory"):
                if not path.endswith(".json"):
                    continue
                entry = factory_files.setdefault((repo.name, blob), {
                    "repo": repo.name, "blob": blob, "first_tag": tag, "tags": [], "paths": set(),
                    "data": repo.show(tag, path),
                })
                if tag not in entry["tags"]:
                    entry["tags"].append(tag)
                entry["paths"].add(path)

    for entry in factory_files.values():
        groups[tag_to_group[(entry["repo"], entry["first_tag"])]]["factory"].append(entry)

    print(f"{len(groups)} harness groups, {len(factory_files)} distinct factory files", flush=True)

    # ---- pass 2: build and run one harness per group ---------------------------------------------
    manifest_layouts = {}
    manifest_files = []

    out = args.out
    for sub in out.iterdir() if out.exists() else []:
        if sub.is_dir():
            shutil.rmtree(sub)
    out.mkdir(parents=True, exist_ok=True)

    ordered = sorted(groups.values(), key=lambda g: (g["repo"], version_key(g["tag"])))

    # Extract every group's sources, then configure and build once: the JUCE
    # modules are compiled a single time, each group adds only its own sources.
    for group in ordered:
        group["name"] = f"{group['repo']}_{group['tag'].replace('.', '_')}"
        gdir = work / "groups" / group["name"]
        group["dir"] = gdir
        group["src_dir"] = gdir / "src"
        group["import_dir"] = gdir / "import"
        group["out_dir"] = gdir / "out"

        for path in (group["src_dir"], group["import_dir"], group["out_dir"]):
            if path.exists():
                shutil.rmtree(path)
        for path, data in group["files"].items():
            target = gdir / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
        group["import_dir"].mkdir(parents=True, exist_ok=True)
        group["out_dir"].mkdir(parents=True, exist_ok=True)

        for entry in group["factory"]:
            stem = Path(sorted(entry["paths"])[0]).stem
            (group["import_dir"] / f"{entry['blob'][:8]}-{stem}.json").write_bytes(entry["data"])

    groups_file = work / "groups.cmake"
    lines = ["set(LEGACY_GROUP_NAMES " + " ".join(g["name"] for g in ordered) + ")"]
    for group in ordered:
        lines.append(f'set(LEGACY_GROUP_{group["name"]}_SRC "{group["src_dir"]}")')
        lines.append(f'set(LEGACY_GROUP_{group["name"]}_NAMESPACE "{group["namespace"]}")')
    groups_file.write_text("\n".join(lines) + "\n")

    build_dir = work / "build"
    wait_for_low_load()
    run(["cmake", "-S", harness_dir, "-B", build_dir, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         f"-DLEGACY_GROUPS_FILE={groups_file}", f"-DLEGACY_CPM_FILE={cpm_file}",
         f"-DLEGACY_JUCE_TAG={args.juce_tag}"], env=env)
    wait_for_low_load()
    run(["cmake", "--build", build_dir, "--parallel", "4"], env=env)

    for group in ordered:
        repo_name, tag = group["repo"], group["tag"]
        layout_key = f"{repo_name}@{tag}"
        print(f"== {layout_key} (covers {', '.join(group['tags'])}) writer={group['writer_blob'][:8]}", flush=True)

        out_dir, import_dir = group["out_dir"], group["import_dir"]

        header_text = group["files"]["src/presets/PresetManager.h"].decode()
        effective_config = {}
        harness_flags = []

        if repo_name == "nave" and "migrateFromSchemaVersion" in header_text:
            harness_flags.append("--nave-migration")
            effective_config["schemaMigration"] = ("alignMode is pinned to its first choice for presets declaring "
                                                   "stateVersion < 2 (stand-in for IrState::migrateParametersIfNeeded, "
                                                   "nave src/state/IrStateSerialization.cpp)")
        if repo_name == "crypta" and "legacyParameterDefaults" in header_text:
            harness_flags += ["--legacy-cutoff", CRYPTA_LEGACY_CUTOFF]
            for pid, value in CRYPTA_LEGACY_DEFAULTS.items():
                harness_flags += ["--legacy-default", f"{pid}={value}"]
            effective_config["legacyParameterCutoffVersion"] = CRYPTA_LEGACY_CUTOFF
            effective_config["legacyParameterDefaults"] = CRYPTA_LEGACY_DEFAULTS
        if repo_name == "crypta" and "src/presets/IrReference.cpp" in group["files"]:
            harness_flags.append("--ir-reference")

        plugin_id = None
        for entry in group["factory"]:
            plugin_id = json.loads(entry["data"])["plugin"]
            break
        plugin_id = plugin_id or f"com.yvesvogl.{repo_name}"

        run([build_dir / f"writer_{group['name']}", "--plugin-id", plugin_id, "--plugin-name", repo_name.capitalize(),
             "--plugin-version", tag.lstrip("v"), "--out", out_dir, "--import-dir", import_dir, *harness_flags])

        result = json.loads((out_dir / "result.json").read_text())

        manifest_layouts[layout_key] = {
            "repo": repo_name,
            "tag": tag,
            "tagsCovered": group["tags"],
            "pluginId": plugin_id,
            "pluginVersionWritten": tag.lstrip("v"),
            "writer": {"path": "src/presets/PresetManager.cpp", "blob": group["writer_blob"],
                       "headerBlob": group["header_blob"]},
            "layoutSources": {"ParameterLayout.cpp": group["layout_blob"], "ParameterIds.h": group["ids_blob"]},
            "oldCodeConfig": effective_config,
            "parameters": result["layout"],
        }

        # user files, written by the compiled historical writer
        for user in result["user"]:
            data = (out_dir / user["file"]).read_bytes()
            rel = f"{repo_name}/user/{tag}/{user['scenario']}.basilicapreset"
            target = out / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            manifest_files.append({
                "path": rel,
                "kind": "user",
                "repo": repo_name,
                "pluginId": plugin_id,
                "layout": layout_key,
                "tags": group["tags"],
                "provenance": f"generated by the compiled historical writer {repo_name}@{tag} "
                              f"src/presets/PresetManager.cpp (blob {group['writer_blob']})",
                "generator": {"tool": "tools/legacy-preset-writer", "scenario": user["scenario"],
                              "presetName": user["name"], "writerBlob": group["writer_blob"],
                              "buildTag": tag, "juce": args.juce_tag},
                "blob": git_blob_sha1(data),
                "sha256": sha256_hex(data),
                "accepted": True,
                "writtenValues": user["written"],
                "expected": user["expected"],
            })

        # factory files, copied from the tag, loaded by the compiled historical importer
        imported = {r["file"]: r for r in result["imports"]}
        for entry in group["factory"]:
            stem = Path(sorted(entry["paths"])[0]).stem
            imported_name = f"{entry['blob'][:8]}-{stem}.json"
            record = imported[imported_name]
            rel = f"{entry['repo']}/factory/{stem}.{entry['blob'][:8]}.json"
            target = out / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(entry["data"])
            manifest_files.append({
                "path": rel,
                "kind": "factory",
                "repo": entry["repo"],
                "pluginId": json.loads(entry["data"])["plugin"],
                "layout": layout_key,
                "tags": entry["tags"],
                "provenance": f"git {entry['repo']} tags {', '.join(entry['tags'])}: "
                              f"{', '.join(sorted(entry['paths']))} (blob {entry['blob']})",
                "source": {"repo": entry["repo"], "tag": entry["first_tag"], "paths": sorted(entry["paths"]),
                           "blob": entry["blob"]},
                "blob": entry["blob"],
                "sha256": sha256_hex(entry["data"]),
                "accepted": record["accepted"],
                **({"expected": record["expected"]} if record["accepted"] else {}),
            })

    manifest_files.sort(key=lambda f: f["path"])
    manifest = {
        "schema": 1,
        "description": "Preset files written or shipped by released Basilica Audio plugins, with the "
                       "parameter values the releasing code applied when loading each one.",
        "generator": {"tool": "tools/legacy-preset-writer/generate_corpus.py",
                      "juceUsedForWriters": args.juce_tag,
                      "note": "expected values are plain parameter values as read back from the parameter "
                              "after the old PresetManager loaded the file"},
        "layouts": dict(sorted(manifest_layouts.items())),
        "files": manifest_files,
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=1, sort_keys=False) + "\n")
    print(f"wrote {len(manifest_files)} files, {len(manifest_layouts)} layouts to {out}")


if __name__ == "__main__":
    sys.exit(main())
