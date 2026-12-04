"""Render every Vocadito v3 mono track through actual EngineCore, no audio redistribution.
Measures continuity/level only; NOT listening or pitch quality qualification.
Bittner et al. (2021), CC BY 4.0, doi:10.5281/zenodo.5578807.
"""
import array
import hashlib
import io
import json
import math
import os
import pathlib
import re
import subprocess
import sys
import wave
import zipfile
from corpus_eval import MD5

archive, executable, output = sys.argv[1:4]
delay = sys.argv[4] if len(sys.argv)>4 else "24"
with open(archive, "rb") as f:
    if hashlib.file_digest(f, "md5").hexdigest() != MD5:
        raise ValueError("Corpus checksum")
def evaluate(delay):
    tracks = []
    with zipfile.ZipFile(archive) as z:
        names = sorted(n for n in z.namelist() if pathlib.PurePosixPath(n).name.startswith("vocadito_") and n.endswith(".wav") and not n.startswith("__MACOSX/"))
        if len(names) != 40:
            raise ValueError("Expected 40 tracks")
        for n in names:
            with wave.open(io.BytesIO(z.read(n)), "rb") as w:
                if w.getnchannels() != 1 or w.getsampwidth() != 2:
                    raise ValueError(n)
                rate, pcm = w.getframerate(), w.readframes(w.getnframes())
            r = subprocess.run([str(pathlib.Path(executable).resolve()), str(rate), delay], input=pcm, capture_output=True, check=True, timeout=45,
                               env=dict(os.environ, ANTIVALS_TRACE_EVENTS="1"))
            a, b = array.array("h"), array.array("f")
            a.frombytes(pcm)
            b.frombytes(r.stdout)
            if sys.byteorder != "little":
                a.byteswap(); b.byteswap()
            if len(a) != len(b) or not a or not all(math.isfinite(v) for v in b):
                raise ValueError("Output length/finite failure: " + n)
            m = re.search(r"wet_samples=(\d+).*faults=(\d+)", r.stderr.decode())
            if not m:
                raise ValueError("Missing renderer evidence")
            energy_a = sum((v/32768)**2 for v in a)
            energy_b = sum(v*v for v in b)
            db = 10*math.log10(energy_b/energy_a) if energy_a>0 and energy_b>0 else None
            log=r.stderr.decode()
            seam = re.search(r"seams=(\d+) phase_refinements=(\d+)", log)
            events=[dict(sample=int(s),type=k,reason=int(q),hz=float(f),ratio=float(r),wet=float(w))
                    for s,k,q,f,r,w in re.findall(r"event sample=(\d+) type=(\w+) reason=(\d+) hz=([^ ]+) ratio=([^ ]+) wet=([^\s]+)",log)]
            # Aligned nonoverlapping 20ms local energy, exclude low-energy
            # source windows (-45dBFS) to avoid meaningless silence ratios.
            size = max(1, round(rate * .020))
            local = []
            severe_locations = []
            for start in range(0, len(a)-size+1, size):
                ea = sum((v/32768)**2 for v in a[start:start+size])
                if ea/size < 10**(-45/10):
                    continue
                eb = sum(v*v for v in b[start:start+size])
                db_local=10*math.log10(max(eb, 1e-30)/ea)
                local.append(db_local)
                if db_local < -6:
                    nearby=[dict(ev,offset_ms=1000*(ev["sample"]-start)/rate)
                            for ev in events if start-round(.040*rate)<=ev["sample"]<=start+size+round(.040*rate)]
                    severe_locations.append(dict(sample=start,time_s=start/rate,delta_db=db_local,
                                                 input_rms_dbfs=10*math.log10(ea/size),
                                                 output_rms_dbfs=10*math.log10(max(eb,1e-30)/size),
                                                 nearby_events=nearby))
            worst_windows = sorted(local)[:5]
            local.sort()
            tracks.append(dict(track=pathlib.PurePosixPath(n).name, samples=len(a), wet_samples=int(m[1]), renderer_faults=int(m[2]), peak=max(map(abs,b)), rms_delta_db=db,
                               bridged_seams=int(seam[1]) if seam else None, phase_refinements=int(seam[2]) if seam else None,
                               severe_locations=severe_locations, worst_windows_db=worst_windows,
                               event_count=len(events), envelope_reuses=int(re.search(r"envelope_reuses=(\d+)",log)[1]) if "envelope_reuses=" in log else None, tail_releases=int(re.search(r"tail_releases=(\d+)",log)[1]) if "tail_releases=" in log else None, seam_reasons={key:int(re.search(key+r"=(\d+)",log)[1]) for key in ("seam_generation","seam_grain","seam_read") if key+"=" in log},
                               anchored_marks=int(re.search(r"anchored_marks=(\d+)",r.stderr.decode())[1]) if "anchored_marks=" in r.stderr.decode() else None,
                               planned_releases=int(re.search(r"planned_releases=(\d+)",r.stderr.decode())[1]) if "planned_releases=" in r.stderr.decode() else None,
                               envelope_grains=int(re.search(r"envelope_grains=(\d+)",r.stderr.decode())[1]) if "envelope_grains=" in r.stderr.decode() else None,
                               local_windows=len(local), local_dips_below_minus_6db=sum(v < -6 for v in local),
                               local_p01_db=local[int(.01*(len(local)-1))] if local else None))
    summary = dict(delay_ms=float(delay), tracks=len(tracks), samples=sum(t["samples"] for t in tracks), wet_samples=sum(t["wet_samples"] for t in tracks), renderer_faults=sum(t["renderer_faults"] for t in tracks), max_peak=max(t["peak"] for t in tracks), max_abs_rms_delta_db=max(abs(t["rms_delta_db"]) for t in tracks if t["rms_delta_db"] is not None))
    summary.update(bridged_seams=sum(t["bridged_seams"] or 0 for t in tracks) if all(t["bridged_seams"] is not None for t in tracks) else None,
                   phase_refinements=sum(t["phase_refinements"] or 0 for t in tracks) if all(t["phase_refinements"] is not None for t in tracks) else None,
                   local_windows=sum(t["local_windows"] for t in tracks),
                   local_dips_below_minus_6db=sum(t["local_dips_below_minus_6db"] for t in tracks))
    for key in ("anchored_marks","planned_releases","envelope_grains","tail_releases","envelope_reuses"):
        summary[key]=sum(t[key] for t in tracks) if all(t[key] is not None for t in tracks) else None
    summary["seam_reasons"]={key:sum(t["seam_reasons"].get(key,0) for t in tracks) for key in ("seam_generation","seam_grain","seam_read")} if all(t["seam_reasons"] for t in tracks) else None
    summary["severe_locations"]=[dict(track=t["track"],**loc) for t in tracks for loc in t["severe_locations"]]
    return dict(summary=summary, per_track=tracks)

result = evaluate(delay)
summary = result['summary']
if len(sys.argv) == 4:
    result['live_candidate'] = evaluate('8')
    print(json.dumps({k:v for k,v in result['live_candidate']['summary'].items() if k!="severe_locations"}))
    print("live_severe_locations="+json.dumps(result['live_candidate']['summary']["severe_locations"][:3]))
pathlib.Path(output).write_text(json.dumps(result, indent=2)+'\n')
print(json.dumps({k:v for k,v in summary.items() if k!="severe_locations"}))
for candidate in (summary, result.get('live_candidate', {}).get('summary', summary)):
    if candidate['renderer_faults'] != 0:
        raise ValueError('Renderer faults')
    if candidate['max_abs_rms_delta_db'] > 1:
        raise ValueError('Unexpected corpus RMS change')
