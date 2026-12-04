"""Fixed independent professional-vocal subset, no tuning or audio redistribution.
VocalSet v1 DOI 10.5281/zenodo.1193957. Continuity/level measures only.
Select one lexicographically first file per singer per predeclared cell:
long-tone straight, scale vibrato, scale breathy (if available). Report missing cells; no replacement
based on output quality. Full archive checksum verified in CI.
"""
import array, hashlib, io, json, math, os, pathlib, re, subprocess, sys, wave, zipfile
if sys.argv[1]=="--gate":
    r=json.loads(pathlib.Path(sys.argv[2]).read_text())
    s=r["summary"]
    if s["singers"]!=20 or s["clips"]<40 or any(sum(x["technique"]==t for x in r["per_clip"])<10 for t in ("straight","vibrato","breathy")) or s["faults"] or s["nonfinite"] or s["max_peak"]>1.000001:
        raise ValueError("professional vocal basic safety/coverage gate")
    print("M7 professional corpus basic safety PASS; acoustic dips/RMS/seams remain reported, not perceptual certification")
    sys.exit(0)
archive,exe,output=sys.argv[1:4]
exe=str(pathlib.Path(exe).resolve())
techniques=("straight","vibrato","breathy")
contexts={"straight":("long_tones","longtones","long_tone"),"vibrato":("scales",),"breathy":("scales",)}
with open(archive,"rb") as f:
    if hashlib.file_digest(f,"md5").hexdigest()!="c44f60d34b8724b9a6f6d15e0a3158a9":raise ValueError("VocalSet checksum")
def unpack(z,name):
    with wave.open(io.BytesIO(z.read(name)),"rb") as w:
        rate,width,channels=w.getframerate(),w.getsampwidth(),w.getnchannels()
        if rate not in (44100,48000,96000) or channels!=1 or width not in (2,3,4):raise ValueError("Unexpected source format "+name)
        if w.getnframes()>rate*60:raise ValueError("Unexpected duration")
        pcm=w.readframes(w.getnframes())
    if width!=2:
        # PCM integer conversion, no normalization, no resample.
        a=array.array("h",(int.from_bytes(pcm[i:i+width],"little",signed=True)>>(8*(width-2)) for i in range(0,len(pcm),width)))
        if sys.byteorder!="little":a.byteswap()
        pcm=a.tobytes()
    return rate,pcm,width
rows=[];missing=[]
with zipfile.ZipFile(archive) as z:
    chosen={};singers=set()
    for n in sorted(z.namelist()):
        if not n.lower().endswith(".wav") or "__MACOSX" in n:continue
        parts=pathlib.PurePosixPath(n.lower()).parts
        singer=next((p for p in parts if re.fullmatch(r"(?:female|male)[_ -]?\d+",p)),None)
        if not singer:continue
        singers.add(singer)
        for t in techniques:
            if t in parts and any(c in parts for c in contexts[t]):chosen.setdefault((singer,t),n)
    if len(singers)!=20:raise ValueError("unexpected singer set "+repr(sorted(singers)))
    for singer in sorted(singers):
        for tech in techniques:
            n=chosen.get((singer,tech))
            if n is None:missing.append([singer,tech]);continue
            rate,pcm,width=unpack(z,n)
            r=subprocess.run([exe,str(rate),"8"],input=pcm,capture_output=True,check=True,timeout=45,env=dict(os.environ,ANTIVALS_TRACE_EVENTS="1"))
            a,b=array.array("h"),array.array("f");a.frombytes(pcm);b.frombytes(r.stdout)
            if sys.byteorder!="little":a.byteswap();b.byteswap()
            if len(a)!=len(b) or not a:raise ValueError("PCM length mismatch")
            log=r.stderr.decode()
            def count(k):
                m=re.search(r"\b"+k+r"=(\d+)",log)
                if not m:raise ValueError("missing "+k)
                return int(m[1])
            nonfinite=sum(not math.isfinite(x) for x in b)
            if nonfinite:raise ValueError("nonfinite output")
            ea=sum((x/32768)**2 for x in a);eb=sum(x*x for x in b)
            rms=10*math.log10(max(eb,1e-30)/max(ea,1e-30))
            size=round(rate*.020);dips=[]
            for i in range(0,len(a)-size+1,size):
                x=sum((v/32768)**2 for v in a[i:i+size])
                if x/size<10**(-4.5):continue
                y=sum(v*v for v in b[i:i+size])
                d=10*math.log10(max(y,1e-30)/x)
                if d< -6:dips.append(dict(time_s=i/rate,db=d))
            rows.append(dict(singer=singer,technique=tech,path=n,rate=rate,source_width=width,samples=len(a),peak=max(map(abs,b)),rms_delta_db=rms,faults=count("faults"),nonfinite=nonfinite,wet_samples=count("wet_samples"),seams=count("seams"),anchored_marks=count("anchored_marks"),envelope_grains=count("envelope_grains"),dips=dips))
summary=dict(singers=len({x["singer"] for x in rows}),clips=len(rows),samples=sum(x["samples"] for x in rows),faults=sum(x["faults"] for x in rows),nonfinite=sum(x["nonfinite"] for x in rows),max_peak=max(x["peak"] for x in rows),max_abs_rms_delta_db=max(abs(x["rms_delta_db"]) for x in rows),seams=sum(x["seams"] for x in rows),severe_dips=sum(len(x["dips"]) for x in rows),wet_samples=sum(x["wet_samples"] for x in rows),envelope_grains=sum(x["envelope_grains"] for x in rows),missing_cells=missing)
pathlib.Path(output).write_text(json.dumps(dict(dataset="VocalSet v1",source_md5="c44f60d34b8724b9a6f6d15e0a3158a9",selection="fixed lexicographic straight long-tone / vibrato scale / breathy scale per singer",summary=summary,per_clip=rows),indent=2)+"\n")
print("m7_professional_vocal="+json.dumps(summary))
