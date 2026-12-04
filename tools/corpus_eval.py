"""Exploratory real-vocal detector evaluation; no threshold fitting or shipping claim.
Vocadito v3: Bittner, Pasalo, Bosch, Meseguer-Brocal, Rubinstein (2021), CC BY 4.0.
https://doi.org/10.5281/zenodo.5578807 ; archive checksum as published by mirdata.
Archive is not extracted or redistributed. Metrics exclude annotated voiced F0 outside 70–1000 Hz.
"""
import argparse
import bisect
import csv
import hashlib
import io
import json
import math
import pathlib
import subprocess
import wave
import zipfile

MD5 = "dea40fd18f14d899643c4ba221b33a46"


def nearest(times, values, t):
    i = bisect.bisect_left(times, t)
    candidates = [j for j in (i - 1, i) if 0 <= j < len(times)]
    if not candidates:
        return None
    j = min(candidates, key=lambda j: abs(times[j] - t))
    return values[j] if abs(times[j] - t) <= 0.02 else None


def scores():
    return dict(voiced=0, unvoiced=0, correct=0, detected=0, false_voiced=0, octave=0, out_of_range=0, unmatched=0)


def accumulate(s, ref, estimate):
    if ref is None:
        s["unmatched"] += 1
    elif ref == 0:
        s["unvoiced"] += 1
        s["false_voiced"] += estimate > 0
    elif 70 <= ref <= 1000:
        s["voiced"] += 1
        if estimate > 0:
            s["detected"] += 1
            error = 1200 * math.log2(estimate / ref)
            s["correct"] += abs(error) <= 50
            octaves = round(error / 1200)
            s["octave"] += octaves != 0 and abs(error - 1200 * octaves) <= 50
    else:
        s["out_of_range"] += 1


def report(s):
    def pct(a, b):
        return round(100 * a / b, 3) if b else None
    return dict(s, rpa_pct=pct(s["correct"], s["voiced"]), recall_pct=pct(s["detected"], s["voiced"]), false_alarm_pct=pct(s["false_voiced"], s["unvoiced"]), octave_pct=pct(s["octave"], s["voiced"]))


def evaluate(archive, executable, expected_tracks):
    totals = {k: scores() for k in (f"{d}_{t}" for t in ("live", "center") for d in ("yin", "nsdf", "agreed", "tracked"))}
    tracks = []
    with zipfile.ZipFile(archive) as z:
        files = {pathlib.PurePosixPath(n).name: n for n in z.namelist() if not n.startswith("__MACOSX/") and not pathlib.PurePosixPath(n).name.startswith(".")}
        audio = sorted(n for n in files if n.startswith("vocadito_") and n.endswith(".wav"))
        if len(audio) != expected_tracks:
            raise ValueError(f"Expected {expected_tracks} vocal tracks, found {len(audio)}")
        for name in audio:
            key = pathlib.PurePosixPath(name).stem
            anno = files[key + "_f0.csv"]
            with wave.open(io.BytesIO(z.read(files[name])), "rb") as w:
                if w.getnchannels() != 1 or w.getsampwidth() != 2 or w.getcomptype() != "NONE":
                    raise ValueError(f"Unexpected PCM format: {name}")
                rate, pcm = w.getframerate(), w.readframes(w.getnframes())
            pairs = [(float(a), float(b)) for a, b, *_ in csv.reader(io.StringIO(z.read(anno).decode("utf-8-sig"))) if a.strip()]
            if not pairs or any(not math.isfinite(t) or not math.isfinite(f) or f < 0 for t, f in pairs):
                raise ValueError(f"Invalid annotation: {anno}")
            pairs.sort()
            times, values = zip(*pairs)
            trace = subprocess.run([str(pathlib.Path(executable).resolve()), str(rate)], input=pcm, capture_output=True, check=True, timeout=30)
            result = {k: scores() for k in totals}
            for row in csv.DictReader(io.StringIO(trace.stdout.decode("ascii"))):
                end = (int(row["end_sample"]) - 1) / rate
                center = end - int(row["evidence_samples"]) / (2 * rate)
                for timing, t in (("live", end), ("center", center)):
                    ref = nearest(times, values, t)
                    for detector in ("yin", "nsdf", "agreed", "tracked"):
                        f = float(row[detector + "_hz"])
                        if not math.isfinite(f) or f < 0:
                            raise ValueError("Invalid detector trace")
                        accumulate(result[detector + "_" + timing], ref, f)
            if sum(result["yin_live"].values()) == 0:
                raise ValueError(f"Empty trace for {name}")
            for k, count in result.items():
                for metric, val in count.items():
                    totals[k][metric] += val
            tracks.append({"track": key, "metrics": {k: report(v) for k, v in result.items()}})
    if not totals["yin_live"]["voiced"]:
        raise ValueError("No in-range annotated voiced frames evaluated")
    return {"tracks": len(tracks), "aggregate": {k: report(v) for k, v in totals.items()}, "per_track": tracks}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive")
    p.add_argument("executable")
    p.add_argument("output")
    a = p.parse_args()
    with open(a.archive, "rb") as f:
        digest = hashlib.file_digest(f, "md5").hexdigest()
    if digest != MD5:
        raise ValueError(f"Vocadito archive checksum mismatch: {digest}")
    data = evaluate(a.archive, a.executable, 40)
    data["dataset"] = "Vocadito v3, doi:10.5281/zenodo.5578807, CC BY 4.0"
    data["archive_md5"] = digest
    pathlib.Path(a.output).write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({k: v for k, v in data.items() if k != "per_track"}, indent=2))


if __name__ == "__main__":
    main()
