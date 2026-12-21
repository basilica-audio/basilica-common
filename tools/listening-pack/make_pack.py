#!/usr/bin/env python3
"""Builds listening-packs/: self-synthesised DI, old/new renders, numbers, index.html.

usage: make_pack.py <workdir with the source clones>
Old = bundles installed in ~/Library/Audio/Plug-Ins/VST3 (only read). New = dist/VST3.
"""
import html
import json
import re
import subprocess
import sys
from pathlib import Path

import numpy as np

DIST = Path(__file__).resolve().parent.parent
RENDER = DIST / "tools" / "render-bin"
PACKS = DIST / "listening-packs"
INSTALLED = Path.home() / "Library/Audio/Plug-Ins/VST3"
WORK = Path(sys.argv[1]).resolve()
SR = 48000
OLD_COMMIT = {"tenebrae": "29c5944", "nave": "31a2cae", "overture": "d2d7450"}

PLUGINS = {
    "tenebrae": {
        "presets": [("Default", None), ("Foundation Chug", "foundationChug"),
                    ("Low-Tuned Percussive", "lowTunedPercussive")],
        "listen": "The gaps between notes on a noisy input should now go silent. Check that note tails "
                  "still ring out naturally and palm mutes are not chopped. Gate numbers were measured "
                  "before; the feel has not been heard by anyone.",
    },
    "nave": {
        "presets": [("Default", None), ("Tight Stack", "tightStack"), ("Dark Vintage", "darkVintage")],
        "listen": "Default: the old build loads no cabinet, the new one a bundled 4x12. Presets: both "
                  "builds get the same IR files, so the difference is the IR level (new is expected to be "
                  "about 9-13 dB louder; listen to the unmatched pair and check the gain staging). The "
                  "voicings are unheard.",
    },
    "overture": {
        "presets": [("Default", None), ("Classic Boost", "classicBoost"),
                    ("Tight Rhythm Gate", "tightRhythmGate")],
        "listen": "Insert it before an amp: the new one should be a tight 808-style push, the old one did "
                  "not boost. Use the unmatched pair to judge the level, the matched pair for tone.",
    },
}

# ---------------------------------------------------------------- test signals
rng = np.random.default_rng(1)


def pluck(freq, seconds, mute):
    """Karplus-Strong string; mute=True gives a palm-muted note."""
    n, period = int(seconds * SR), int(round(SR / freq))
    out = np.zeros(n)
    burst = np.convolve(rng.uniform(-1, 1, period), np.ones(4) / 4, mode="same")
    out[:period] = burst
    decay = 0.96 if mute else 0.997
    previous = 0.0
    for i in range(period, n):
        current = out[i - period]
        out[i] = decay * 0.5 * (current + previous)
        previous = current
    fade = int(0.008 * SR)
    out[-fade:] *= np.linspace(1, 0, fade)
    return out


def make_di(root):
    """A riff with rests, then a sustained note. Returns signal and the rest windows."""
    parts, gaps, position = [], [], 0

    def add(signal):
        nonlocal position
        parts.append(signal)
        position += len(signal)

    def rest(seconds):
        gaps.append((position + int(0.25 * SR), position + int(seconds * SR)))
        add(np.zeros(int(seconds * SR)))

    rest(0.8)
    for _ in range(2):
        for _ in range(6):
            add(pluck(root, 0.18, True))
        add(pluck(root * 1.5, 0.4, False))
        add(pluck(root * 1.3348, 0.4, False))
        rest(0.8)
    add(pluck(root * 2, 3.5, False))
    rest(1.2)
    di = np.concatenate(parts)
    di *= 10 ** (-12 / 20) / np.max(np.abs(di))
    di += rng.normal(0, 10 ** (-70 / 20), len(di))
    return di.astype(np.float32), gaps


# ---------------------------------------------------------------- audio helpers
def write_wav(path, mono):
    stereo = np.repeat(mono[:, None], 2, axis=1)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str(SR), "-ac", "2", "-i", "-",
                    "-c:a", "pcm_f32le", str(path)], input=stereo.astype("<f4").tobytes(), check=True)


def read_wav(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-f", "f32le", "-ac", "2", "-"],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, dtype="<f4").reshape(-1, 2).astype(np.float64)


def lufs(path):
    log = subprocess.run(["ffmpeg", "-nostats", "-i", str(path), "-af", "ebur128", "-f", "null", "-"],
                         capture_output=True, text=True, check=True).stderr
    return float(re.findall(r"I:\s+(-?[\d.]+) LUFS", log)[-1])


def save16(path, data):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str(SR), "-ac", "2", "-i", "-",
                    "-c:a", "pcm_s16le", str(path)], input=data.astype("<f4").tobytes(), check=True)


def db(value):
    return 20 * np.log10(max(value, 1e-9))


def gap_floor(data, gaps):
    samples = np.concatenate([data[a:b, 0] for a, b in gaps])
    return db(np.sqrt(np.mean(samples ** 2)))


BANDS = [("<150", 20, 150), ("150-600", 150, 600), ("600-2k", 600, 2000), ("2k-6k", 2000, 6000),
         (">6k", 6000, 20000)]


def band_levels(data):
    power = np.abs(np.fft.rfft(data[:, 0])) ** 2
    freq = np.fft.rfftfreq(len(data), 1 / SR)
    return [10 * np.log10(np.sum(power[(freq >= lo) & (freq < hi)]) + 1e-12) for _, lo, hi in BANDS]


# ---------------------------------------------------------------- rendering
def preset_args(plugin, side, stem):
    if stem is None:
        return []
    repo = WORK / plugin
    rel = f"presets/factory/{stem}.json"
    new_json = (repo / rel).read_text()
    text = new_json
    if side == "old":
        text = subprocess.run(["git", "-C", str(repo), "show", f"{OLD_COMMIT[plugin]}:{rel}"],
                              capture_output=True, text=True, check=True).stdout
    target = PACKS / plugin / f"{stem}.{side}.json"
    target.write_text(text)
    args = ["--preset", str(target)]
    # Nave: give both builds the IR files the new preset names.
    for slot, ir in json.loads(new_json).get("ir", {}).items():
        wav = repo / "resources/irs" / (ir["name"].lower().replace(" ", "_") + ".wav")
        copy = DIST / "tools/irs" / wav.name
        copy.parent.mkdir(exist_ok=True)
        copy.write_bytes(wav.read_bytes())
        args += [f"--ir-{slot}", str(copy)]
    return args


def render(bundle, di, out, args):
    result = subprocess.run([str(RENDER), str(bundle), str(di), str(out), *args],
                            capture_output=True, text=True, timeout=180)
    return None if result.returncode == 0 else (result.stderr.strip() or f"exit {result.returncode}")


def player(path, label):
    return f"<div><span>{label}</span><audio controls preload=none src='{path}'></audio></div>"


def main():
    PACKS.mkdir(exist_ok=True)
    sections = []
    signals = {"guitar": make_di(82.41), "bass": make_di(41.2)}
    for name, (signal, _) in signals.items():
        write_wav(PACKS / f"di_{name}.wav", signal)

    for plugin, info in PLUGINS.items():
        product = plugin.capitalize()
        folder = PACKS / plugin
        folder.mkdir(exist_ok=True)
        rows = [f"<h2>{product}</h2><p>{html.escape(info['listen'])}</p>"]
        for label, stem in info["presets"]:
            for source, (_, gaps) in signals.items():
                di = PACKS / f"di_{source}.wav"
                base = f"{stem or 'default'}_{source}"
                audio, errors = {}, []
                for side, bundle in (("old", INSTALLED / f"{product}.vst3"), ("new", DIST / "VST3" / f"{product}.vst3")):
                    raw = folder / f"{base}_{side}.float.wav"
                    error = render(bundle, di, raw, preset_args(plugin, side, stem))
                    if error:
                        errors.append(f"{side}: {error}")
                    else:
                        audio[side] = (read_wav(raw), lufs(raw))
                        raw.unlink()
                rows.append(f"<h3>{label} — {source}</h3>")
                if errors:
                    rows.append(f"<p class=err>Could not render: {html.escape('; '.join(errors))}</p>")
                    print(plugin, label, source, errors)
                if len(audio) < 2:
                    continue
                (old, old_lufs), (new, new_lufs) = audio["old"], audio["new"]
                gain = 10 ** ((old_lufs - new_lufs) / 20)
                matched = new * gain
                # One common attenuation keeps the pair's level difference and avoids clipping.
                trim = min(1.0, 0.98 / max(np.abs(old).max(), np.abs(new).max(), np.abs(matched).max(), 1e-9))
                for suffix, data in (("old", old), ("new", new), ("new_matched", matched)):
                    save16(folder / f"{base}_{suffix}.wav", data * trim)
                delta = [n - o for n, o in zip(band_levels(matched), band_levels(old))]
                rows.append("<div class=players>"
                            + player(f"{plugin}/{base}_old.wav", "Old (installed)")
                            + player(f"{plugin}/{base}_new_matched.wav", "New, loudness-matched")
                            + player(f"{plugin}/{base}_new.wav", "New, unmatched")
                            + "</div>")
                rows.append(
                    "<table><tr><th></th><th>LUFS-I</th><th>peak dBFS</th><th>gap floor dBFS</th></tr>"
                    f"<tr><td>old</td><td>{old_lufs:.1f}</td><td>{db(np.abs(old).max()):.1f}</td><td>{gap_floor(old, gaps):.1f}</td></tr>"
                    f"<tr><td>new</td><td>{new_lufs:.1f}</td><td>{db(np.abs(new).max()):.1f}</td><td>{gap_floor(new, gaps):.1f}</td></tr></table>"
                    "<p class=spec>Spectrum, new (matched) minus old, dB: "
                    + ", ".join(f"{band} {value:+.1f}" for (band, _, _), value in zip(BANDS, delta))
                    + (f"<br>Playback files of this pair are attenuated by {db(trim):.1f} dB." if trim < 1 else "")
                    + "</p>")
                print(plugin, label, source, f"old {old_lufs:.1f} new {new_lufs:.1f} gap {gap_floor(old, gaps):.1f}/{gap_floor(new, gaps):.1f}",
                      "delta", [round(float(v), 1) for v in delta])
        sections.append("\n".join(rows))

    (PACKS / "index.html").write_text(
        "<!doctype html><meta charset=utf-8><title>Basilica listening pack</title><style>"
        "body{font:15px system-ui;max-width:1000px;margin:2em auto;padding:0 1em;background:#141414;color:#ddd}"
        ".players{display:flex;gap:1em;flex-wrap:wrap}.players span{display:block;font-size:13px}"
        "table{border-collapse:collapse;margin:.6em 0}td,th{border:1px solid #444;padding:2px 10px}"
        ".spec{font-size:13px;color:#aaa}.err{color:#f88}</style><h1>Basilica listening pack</h1>"
        "<p>Old = the bundles installed on this Mac. New = current main. Test material is synthesised "
        "(plucked and palm-muted riff, sustained note, -70 dBFS noise floor). Matching uses integrated LUFS. "
        "Gap floor = RMS of the rests. Plug-in latency is compensated.</p>" + "\n".join(sections))
    print(PACKS / "index.html")


main()
