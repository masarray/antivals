"""Single-pulse lag, not an ASIO driver query. Aligned PCM16 mono WAVs."""
import argparse, array, sys, wave, json
def load(path,rate):
    with wave.open(path,'rb') as w:
        if (w.getnchannels(),w.getsampwidth(),w.getframerate())!=(1,2,rate):
            raise ValueError("Expected mono PCM16 at requested sample rate")
        if w.getnframes()>rate*30: raise ValueError("Use <=30s isolated pulse")
        a=array.array('h',w.readframes(w.getnframes()))
    if sys.byteorder!='little':a.byteswap()
    if not a or max(map(abs,a))<100:raise ValueError("No clear pulse")
    i=max(range(len(a)),key=lambda j:abs(a[j]))
    if abs(a[i])>=32767:raise ValueError("Clipped pulse")
    return i,len(a)
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('reference');p.add_argument('returned');p.add_argument('--rate',type=int,required=True)
a=p.parse_args()
if a.rate not in (44100,48000,96000):raise ValueError("Unsupported rate")
i,n=load(a.reference,a.rate);j,m=load(a.returned,a.rate)
if n!=m:raise ValueError("Use same timeline and length")
print(json.dumps(dict(reference_peak=i,return_peak=j,lag_samples=j-i,lag_ms=1000*(j-i)/a.rate,method="peak of isolated pulse, same timeline; not automatic PDC measurement"),indent=2))
