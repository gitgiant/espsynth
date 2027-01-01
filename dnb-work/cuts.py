"""Cuts the three songs' break slices and copies their shots into ~/card-kits/all (run on the VM)."""
import json,pathlib,sys,wave
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools"))
import break_cut as b, numpy as np
A=pathlib.Path.home()/"card-kits/all"; E=[0,.5,1,1.5,2,2.5,3,3.5]; out={}
def shot(src,name,secs):                # a 32 kHz copy
    x,r=b.read(src); x=x[:int((secs+.05)*r)]; x=b.resample(x,round(len(x)*32000/r)); m=abs(x).max(); i=(abs(x)*100>=m).argmax(); x=x[i:i+int(secs*32000)]/m*.95
    x[-640:]*=np.linspace(1,0,640); d=A/"DnB Shots"; d.mkdir(exist_ok=True)
    with wave.open(str(d/(name+".wav")),"wb") as w: w.setnchannels(1),w.setsampwidth(2),w.setframerate(32000),w.writeframes((x*32767).astype("<i2").tobytes())
F=A/"Famous Sounds"
shot(F/"Rave stabs/Synth Stab 11 C.wav","Rave Stab Cm",.66); shot(F/"Rave FX/spinback.wav","Spinback",.92); shot(F/"Sirens/Siren Echo A 1 170bpm.wav","Siren A",1.15)
for n in ("Liquid Ahh","Liquid Yeah","Jungle Hey","Piano Cm7","Dark Clank","Reverse Swell"): (A/"DnB Shots"/(n+".wav")).write_bytes((A/"DnB Songs/New"/(n+".wav")).read_bytes())
best=None                               # the Amen whose kicks and snares stand where the record has them
for p in sorted((A/"Amen Breaks").glob("Amen 1*/Amen [0-2][0-9] 1*.wav"))+sorted((A/"Amen Breaks").glob("Amen 1*/Amen Early*.wav")):
    x,r=b.read(p); beats=round(len(x)/r*float(p.stem.split()[-1][:-3])/60)
    if beats!=8: continue
    w=[]
    for e in E:
        s=x[int(e/beats*len(x)):][:int(.09*r)]; f=np.fft.rfftfreq(len(s),1/r); P=abs(np.fft.rfft(s*np.hanning(len(s))))**2
        w.append([10*np.log10(P[(f>=lo)&(f<hi)].sum()+1e-9) for lo,hi in((30,130),(1200,6000))])
    lo,hi=zip(*w); score=(lo[0]+lo[1]+lo[5])/3-(lo[2]+lo[6]+lo[3])/3+(hi[2]+hi[6])/2-(hi[0]+hi[3]+hi[4])/3
    print(f"{p.stem}: score {score:.1f}  low "+" ".join(f"{v:.0f}" for v in lo)+"  snap "+" ".join(f"{v:.0f}" for v in hi))
    if best is None or score>best[0]: best=(score,p)
print("Amen:",best[1].name)
out["amen"]=b.cut(best[1],8,166,A/"DnB Tiger","Amen",E+[1,1,7],1.0)
out["mule"]=b.cut(A/"Famous Breaks/Funky Mule/Funky Mule 1 133.7bpm.wav",8,174,A/"DnB Undertow","Mule",E,1.0)
out["think"]=b.cut(A/"Famous Breaks/Think (About It)/Think 5 114bpm.wav",4,172,A/"DnB Boats","Think",E,1.0)
pathlib.Path(__file__).with_name("cuts.json").write_text(json.dumps(out))
