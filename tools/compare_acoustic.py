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
summary=dict(baseline_sha="0279d3128779d105e86a1f5f76bdcdeae8c43d2c",
             baseline_max_rms_db=s["max_abs_rms_delta_db"], candidate_max_rms_db=t["max_abs_rms_delta_db"],
             baseline_severe_dips=s["local_dips_below_minus_6db"], candidate_severe_dips=t["local_dips_below_minus_6db"],
             local_windows=t["local_windows"], candidate_seams=t["bridged_seams"], candidate_refinements=t["phase_refinements"],
             baseline_seams=s["bridged_seams"], candidate_planned_releases=t["planned_releases"], candidate_seam_reasons=t["seam_reasons"],candidate_tail_releases=t["tail_releases"],
             baseline_peak=s["max_peak"],candidate_peak=t["max_peak"],peak_non_regression=t["max_peak"]<=s["max_peak"]+1e-6,
             candidate_anchored_marks=t["anchored_marks"],candidate_envelope_grains=t["envelope_grains"],candidate_envelope_reuses=t["envelope_reuses"],
             baseline_severe_locations=s["severe_locations"],candidate_severe_locations=t["severe_locations"],
             global_rms_non_regression=t["max_abs_rms_delta_db"]<=s["max_abs_rms_delta_db"]+1e-9,
             severe_dip_non_regression=t["local_dips_below_minus_6db"]<=s["local_dips_below_minus_6db"],
             improved_track_rms=sum(abs(r["candidate_rms_db"])<abs(r["baseline_rms_db"]) for r in rows),
             worst_candidate_track=max(rows,key=lambda r:abs(r["candidate_rms_db"]))["track"])
pathlib.Path(output).write_text(json.dumps(dict(summary=summary,per_track=rows),indent=2)+"\n")
print("paired_acoustic="+json.dumps({k:v for k,v in summary.items() if not k.endswith("_locations")}))
print("paired_severe_locations="+json.dumps(dict(baseline=summary["baseline_severe_locations"][:3],candidate=summary["candidate_severe_locations"][:3])))
# Preserve the full report even on a failed comparative gate.
