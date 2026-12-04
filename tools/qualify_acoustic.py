"""Hard admission gates after report artifacts are uploaded.
These are automated regression gates, not production or perceptual certification.
"""
import json
import math
import pathlib
import sys

def read(p):
    return json.loads(pathlib.Path(p).read_text(encoding="utf-8"))

def require(ok, message):
    if not ok:
        raise ValueError(message)

if sys.argv[1] == "cpu":
    standard,dense=map(read,sys.argv[2:4])
    s=standard["summary"]
    require(s["cases"]==36 and len(standard["cases"])==36 and s["ordinary_cpp_allocations"]==0,"standard cases/allocations")
    require(s["all_cases_budget_pass"] and all(math.isfinite(r["mean_ratio"]) and 0<r["mean_ratio"]<=1.2 for r in standard["cases"]),"standard CPU <=1.2x")
    require(len(dense["cases"])==6 and dense["ordinary_cpp_allocations"]==0,"dense cases/allocations")
    require(dense["budget_pass"] and all(math.isfinite(r["ratio"]) and 0<r["ratio"]<=1.2 for r in dense["cases"]),"dense CPU <=1.2x")
    for row in dense["cases"]:
        require(row["candidate_min_envelope_grains"]>0,"dense model activation")
        if row["layout"]=="proportional":
            require(row["candidate_min_shared_models"]>0,"shared model activation")
        if row["layout"]=="independent":
            require(row["candidate_min_dual_models"]>0,"independent model activation")
    print("M6C CPU qualification PASS: 36 standard + 6 active dense, <=1.2x; no ordinary allocations")
elif sys.argv[1] == "corpus":
    report,paired=map(read,sys.argv[2:4])
    p=paired["summary"]
    require(p["baseline_sha"]=="0279d3128779d105e86a1f5f76bdcdeae8c43d2c","paired baseline")
    require(p["global_rms_non_regression"] and p["peak_non_regression"] and p["severe_dip_non_regression"],"paired acoustic non-regression")
    for s in (report["summary"],report["live_candidate"]["summary"]):
        require(s["tracks"]==40 and s["samples"]==36035368 and s["local_windows"]==32707,"exact corpus coverage")
        require(s["renderer_faults"]==0 and s["bridged_seams"]==0 and s["local_dips_below_minus_6db"]==0,"signal integrity")
        require(math.isfinite(s["max_peak"]) and s["max_peak"]<=1.000001,"peak")
        require(s["max_abs_rms_delta_db"]<=.5194237786866592+1e-9,"RMS baseline")
        # Prevent a silent regression by simply disabling correction.
        # Preserve at least 99.9% of the previous accepted research wet count,
        # not a claim of actual annotated pitch accuracy on all voiced frames.
        require(s["wet_samples"]>=19765709*.999 and s["envelope_grains"]>0 and s["anchored_marks"]>0,"research wet/model coverage")
    print("M6C acoustic qualification PASS: paired real PCM, zero severe dips/seams/faults, peak and wet coverage")
else:
    raise ValueError("expected cpu or corpus")
