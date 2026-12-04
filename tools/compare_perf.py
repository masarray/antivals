"""Compare existing engine_perf executables on one runner. No hardware claim."""
import csv
import io
import json
import math
import pathlib
import statistics
import subprocess
import sys

base, candidate, output = sys.argv[1:4]
measurements = {"base": {}, "candidate": {}}
for order in (("base", "candidate"), ("candidate", "base"), ("base", "candidate")):
    for name in order:
        exe = base if name == "base" else candidate
        run = subprocess.run([str(pathlib.Path(exe).resolve())], capture_output=True, text=True, check=True, timeout=90)
        rows = list(csv.DictReader(io.StringIO(run.stdout)))
        if len(rows) != 36:
            raise ValueError("expected 36 benchmark combinations")
        seen = set()
        for row in rows:
            key = (int(row["rate"]), int(row["instances"]), row["block_mode"])
            if key in seen or int(row["ordinary_cpp_allocations"]) != 0:
                raise ValueError("invalid key or allocation")
            seen.add(key)
            fields = [float(row[k]) for k in ("mean_deadline_pct", "p999_deadline_pct", "max_deadline_pct")]
            if not all(math.isfinite(x) and x > 0 for x in fields):
                raise ValueError("invalid measurement")
            measurements[name].setdefault(key, []).append(fields)
if measurements["base"].keys() != measurements["candidate"].keys():
    raise ValueError("benchmark case mismatch")
results = []
for key, base_rows in measurements["base"].items():
    candidate_rows = measurements["candidate"][key]
    if len(base_rows) != 3 or len(candidate_rows) != 3:
        raise ValueError("missing repeats")
    b = statistics.median(x[0] for x in base_rows)
    c = statistics.median(x[0] for x in candidate_rows)
    results.append(dict(rate=key[0], instances=key[1], block_mode=key[2],
                        baseline_median_mean_pct=b, candidate_median_mean_pct=c,
                        mean_ratio=c/b, baseline_runs=base_rows, candidate_runs=candidate_rows))
reference = [r for r in results if r["rate"] == 48000 and r["block_mode"] == "64" and r["instances"] in (1, 16)]
if len(reference) != 2:
    raise ValueError("reference cases missing")
summary = dict(baseline="2a8db157418895da8beb3053d55c0753d33ad1c0",
               reference_budget_pass=all(r["mean_ratio"] <= 1.2 for r in reference),
               all_cases_budget_pass=all(r["mean_ratio"] <= 1.2 for r in results),
               maximum_mean_ratio=max(r["mean_ratio"] for r in results),
               reference_cases=reference, ordinary_cpp_allocations=0, cases=len(results))
pathlib.Path(output).write_text(json.dumps(dict(summary=summary, cases=results), indent=2)+"\n")
print("paired_cpu="+json.dumps(summary))
