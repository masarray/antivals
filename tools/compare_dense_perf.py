"""Compare dense-vowel workload, identical harness on one Windows runner."""
import csv
import io
import json
import math
import pathlib
import statistics
import subprocess
import sys

base,candidate,output=sys.argv[1:4]
data={"base":{},"candidate":{}}
for order in (("base","candidate"),("candidate","base"),("base","candidate")):
    for name in order:
        r=subprocess.run([str(pathlib.Path(base if name=="base" else candidate).resolve())],capture_output=True,text=True,check=True,timeout=90)
        rows=list(csv.DictReader(io.StringIO(r.stdout)))
        if len(rows)!=6:
            raise ValueError("dense case count")
        seen=set()
        for row in rows:
            key=(int(row["instances"]),int(row["stereo"]))
            if key in seen or key not in {(n,m) for n in (1,16) for m in (0,1,2)} or int(row["ordinary_cpp_allocations"]) or (name=="candidate" and int(row["envelope_grains"])<=0):
                raise ValueError("invalid dense benchmark admission")
            seen.add(key)
            vals=[float(row[k]) for k in ("mean_deadline_pct","p999_deadline_pct","max_deadline_pct")]
            if not all(math.isfinite(x) and x>0 for x in vals):
                raise ValueError("invalid timing")
            data[name].setdefault(key,[]).append(dict(timing=vals,envelope_grains=int(row["envelope_grains"]),shared_models=int(row["shared_models"]),dual_models=int(row["dual_models"])))
cases=[]
for key,a in data["base"].items():
    b=data["candidate"][key]
    if len(a)!=3 or len(b)!=3:
        raise ValueError("missing paired repeats")
    bm=statistics.median(x["timing"][0] for x in a)
    cm=statistics.median(x["timing"][0] for x in b)
    cases.append(dict(instances=key[0],stereo=key[1],layout=("mono","proportional","independent")[key[1]],baseline_mean_pct=bm,candidate_mean_pct=cm,ratio=cm/bm,
                      candidate_min_envelope_grains=min(x["envelope_grains"] for x in b),
                      candidate_min_shared_models=min(x["shared_models"] for x in b),candidate_min_dual_models=min(x["dual_models"] for x in b),baseline_runs=a,candidate_runs=b))
summary=dict(baseline="2a8db157418895da8beb3053d55c0753d33ad1c0",cases=cases,
             max_mean_ratio=max(r["ratio"] for r in cases),budget_pass=all(r["ratio"]<=1.2 for r in cases),ordinary_cpp_allocations=0)
pathlib.Path(output).write_text(json.dumps(summary,indent=2)+"\n")
print("dense_paired_cpu="+json.dumps({**summary,"cases":[{k:v for k,v in c.items() if not k.endswith("_runs")} for c in cases]}))
