"""Paired actual PCM regression; not a subjective naturalness score."""
import json
import pathlib
import sys

base_file, candidate_file, output = sys.argv[1:4]
base = json.loads(pathlib.Path(base_file).read_text())
candidate = json.loads(pathlib.Path(candidate_file).read_text())["live_candidate"]
if base["summary"]["delay_ms"] != 8 or candidate["summary"]["delay_ms"] != 8:
    raise ValueError("expected fixed Live8 comparators")
a = {t["track"]: t for t in base["per_track"]}
b = {t["track"]: t for t in candidate["per_track"]}
if len(a) != 40 or a.keys() != b.keys():
    raise ValueError("unmatched corpus tracks")
rows = []
for name in sorted(a):
    x,y=a[name],b[name]
    if (x["samples"],x["local_windows"]) != (y["samples"],y["local_windows"]):
        raise ValueError("mismatched analysis window: "+name)
    if x["renderer_faults"] or y["renderer_faults"]:
        raise ValueError("renderer fault: "+name)
    rows.append(dict(track=name, baseline_rms_db=x["rms_delta_db"], candidate_rms_db=y["rms_delta_db"],
                     baseline_dips=x["local_dips_below_minus_6db"], candidate_dips=y["local_dips_below_minus_6db"],
                     baseline_p01_db=x["local_p01_db"], candidate_p01_db=y["local_p01_db"],
                     candidate_seams=y["bridged_seams"], candidate_refinements=y["phase_refinements"]))
s,t=base["summary"],candidate["summary"]
summary=dict(baseline_sha="3bc05d52b40b90be5cb0d00a6f02eedf73af76e5",
             baseline_max_rms_db=s["max_abs_rms_delta_db"], candidate_max_rms_db=t["max_abs_rms_delta_db"],
             baseline_severe_dips=s["local_dips_below_minus_6db"], candidate_severe_dips=t["local_dips_below_minus_6db"],
             local_windows=t["local_windows"], candidate_seams=t["bridged_seams"], candidate_refinements=t["phase_refinements"],
             global_rms_non_regression=t["max_abs_rms_delta_db"]<=s["max_abs_rms_delta_db"]+1e-9,
             severe_dip_non_regression=t["local_dips_below_minus_6db"]<=s["local_dips_below_minus_6db"],
             improved_track_rms=sum(abs(r["candidate_rms_db"])<abs(r["baseline_rms_db"]) for r in rows),
             worst_candidate_track=max(rows,key=lambda r:abs(r["candidate_rms_db"]))["track"])
pathlib.Path(output).write_text(json.dumps(dict(summary=summary,per_track=rows),indent=2)+"\n")
print("paired_acoustic="+json.dumps(summary))
# Preserve the full report even on a failed comparative gate.
