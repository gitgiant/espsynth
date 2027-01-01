import json,sys,pathlib
R=pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0,str(R/'tools'))
import break_cut
cf=pathlib.Path(__file__).with_name('cuts.json'); CUTS=json.loads(cf.read_text()) if cf.exists() else {}
def song(name,about,tempo,ch,pats,clips):
    o={"name":name,"about":about,"new_song":True,"tempo":tempo,"channels":[],"patterns":[],"playlist":{"write":True,"clips":[]}}
    for i,(n,start,st,kit) in enumerate(ch,1):
        c={"channel":i,"name":n,"start":start,"settings":[{"name":k,"value":str(v)} for k,v in st.items()]}
        if kit: c["kit"]=", ".join(kit)
        o["channels"].append(c)
    ids={}
    for i,(k,(c,bars,loop,notes)) in enumerate(pats.items(),1):
        ids[k]=(i,c)
        o["patterns"].append({"pattern":i,"bars":bars,"parts":[{"channel":c,"loop_bars":loop,"notes":" ".join("%g/%g/%d/%d"%(round(a,3),round(b,3),k2,v) for a,b,k2,v in sorted(notes))}]})
    tracks=[]                                  # a track for each pattern that sounds with another: clips on one track cut each other off
    home={}
    for k in ids:
        mine=[(b,b+n) for q,b,n in clips if q==k]
        t=next((i for i,t in enumerate(tracks) if t[0]==ids[k][1] and all(b>=e or a>=f for a,e in mine for b,f in t[1])),None)
        if t is None: tracks.append((ids[k][1],[])); t=len(tracks)-1
        tracks[t][1].extend(mine); home[k]=t+1
    assert len(tracks)<=16,len(tracks)
    for k,bar,bars in clips: o["playlist"]["clips"].append({"track":home[k],"pattern":ids[k][0],"bar":bar,"bars":bars})
    assert len(pats)<=16
    (R/'songs'/(name.lower().replace(' ','-')+'.json')).write_text(json.dumps(o,indent=1)+"\n")
def slices(key,folder,drums,most=100,choke=1,tune={}):
    first=1
    lv=break_cut.levels(CUTS[key],drums,most) if key in CUTS else [70]*len(drums)
    return [f"{first+i} {d} {tune.get(i+1,0)} {lv[i]} 0 {choke} @/{folder} {i+1}" for i,d in enumerate(drums)]
def steps(s,at=0,step=.25,key=36,hi=118,lo=60,ln=.1):   # X loud, x soft, o ghost
    return [(at+i*step,ln,key,{'X':hi,'x':lo,'o':lo//2}[c]) for i,c in enumerate(s) if c in 'Xxo']
def off(ns,b,tr=0): return [(a+b,l,k+tr,v) for a,l,k,v in ns]
K="DnB "
RD="Retro Drums/"
ALL=pathlib.Path.home()/"card-kits/all"
def swell(tempo):                      # how long the reverse swell is once the synth has trimmed it, in beats
    f=ALL/(K+"Shots/Reverse Swell.wav")
    if not f.exists(): return 2.5
    x,r=break_cut.read(f); a=abs(x); i=(a*100>=a.max()).argmax()
    loud=max(range(i,len(a)),key=lambda j:a[j])      # its loudest moment should meet the beat
    return (loud-i)/r*tempo/60

# ---------------------------------------------------------------- 1. drum and bass: dark rollers, F minor, 174
# kit 1: own kick, snare and hats; channel 2 a funk break above them
f=29
sub=[(0,1.3,f,112),(1.5,.4,f,96),(2.5,1.1,f+3,106),(4,1.3,f,112),(5.75,.2,f,90),(6.5,1.2,f-2,106),
     (8,1.3,f,112),(9.5,.4,f,96),(10.5,1.1,f+3,106),(12,.9,f+5,110),(13.5,.9,f+3,104),(14.5,1.2,f-4,108)]
sub2=[(0,3.4,f-4,112),(4,3.4,f-2,110),(8,2.3,f,112),(10.5,1.2,f+3,106),(12,2.3,f+1,110),(14.5,1.3,f-1,108)]
g=41
# the growl asks in bar 1 and 3, leaves the snares free; velocity opens it
gr=[(0,.45,g,70),(.5,.2,g,50),(1.5,.9,g+12,112),(2.5,.45,g+3,84),(3.5,.4,g,60),
    (6,.45,g-2,80),(6.5,.9,g-2,118),
    (8,.45,g,70),(8.5,.2,g,50),(9.5,.9,g+12,112),(10.5,.45,g+3,84),(11.5,.4,g+5,96),
    (13.5,.22,g+3,100),(13.75,.22,g+3,70),(14.5,1.2,g-4,122)]
gr2=[(1.5,1.3,g-4+12,104),(3.5,.3,g-4,64),(5.5,1.3,g-2+12,112),(7.5,.3,g-2,70),(9.5,.4,g+12,120),(10.5,.3,g+12,80),(11,.3,g+7,96),
     (13.5,.22,g+13,100),(13.75,.22,g+13,80),(14,.22,g+13,60),(14.5,1.2,g+1,122)]
two=steps("X.........X.....")+steps("....X.......X..o",key=38)
two2=steps("X.........X..x..")+steps("....X..o.X..X...",key=38,lo=56)[:0]+steps("....X..o....X..o",key=38)
fillk=steps("X.........x.X...")+[(1,.1,38,116),(2,.1,38,80),(2.5,.1,38,92),(3,.1,38,116),(3.25,.1,38,84),(3.5,.1,38,104),(3.75,.1,38,122)]
roll=sum([[(b+i*s,.1,38,int(40+70*(b+i*s)/16)) for i in range(int(4/s))] for b,s in((0,1),(4,1),(8,.5),(12,.25))],[])
hats=steps("x.X.x.X.x.X.x.Xo",key=42,hi=92,lo=50)
ride=[(i*.5,.1,51,96 if i%2==0 else 66) for i in range(8)]
fm=[0,1,2,3,4,5,6,7]
def chop(seq,base=36,step=.5,v=112): return [(i*step,step,base+s,v) for i,s in enumerate(seq) if s is not None]
song("Undertow Engine","Dark rolling drum and bass in F minor: a hard two-step over a chopped funk break, a sub that leaves the snares alone and a growl that answers it.",174,[
 ("Engine Kit","Techno Kit",{"level":112,"fx1":"Distortion","drvAmt":22,"drvTone":9000,"fx2":"Reverb","reverbSend":6},
   ["1 Kick 0 88 0 0 40 70 20 @Yamaha RX-5/RX-5 Kick 1","3 Snare 0 100 0 0 55 70 20 @Yamaha RX-5/RX-5 Snare 2","7 Hat 0 46 0 1 @Yamaha RX-5/RX-5 Hat closed 1","16 Cymbal 2 40 0.25 0 70 40","14 Cymbal -2 58 1.4"]),
 ("Mule Chops","Techno Kit",{"level":84,"filterType":"High","cutoff":320,"resonance":0,"fx1":"Compressor","cpThresh":-22,"cpRatio":4,"cpGain":6,"fx2":"Limiter","limGain":8},
   slices("mule",K+"Undertow/Mule",["Kick","Shaker","Rim","Shaker","Shaker","Kick","Rim","Shaker"])),
 ("Floor Sub","defaults",{"level":100,"play":"Legato","glide":.04,"o1Wave":"Sine","o1Oct":0,"o2Wave":"Triangle","o2Oct":"+1","o2Level":16,"attack":.004,"decay":.5,"sustain":92,"release":.06,"filterType":"Off","fx1":"Distortion","drvAmt":26,"drvTone":2600},None),
 ("Rust Growl","defaults",{"level":74,"play":"Mono","glide":.03,"o1Wave":"Saw","o2Wave":"Saw","o2Fine":18,"o2Level":95,"o3Wave":"Pulse","o3Width":22,"o3Oct":"-1","o3Level":50,"fold":22,"attack":.003,"decay":.4,"sustain":90,"release":.05,
   "filterType":"LP 24","cutoff":420,"resonance":38,"filterEnv":22,"fAttack":.002,"fDecay":.16,"fSustain":30,"l2Wave":"Sine","l2Sync":"1/8T","l2Key":"Each note","m2Src":"LFO 2","m2Dst":"Cutoff","m2Amt":30,"m3Src":"Velocity","m3Dst":"Cutoff","m3Amt":30,
   "fx1":"Distortion","drvAmt":58,"drvTone":5200,"fx2":"EQ","eqLow":-9,"eqMid":4,"eqMidHz":1100,"fx3":"Compressor","fx4":"Limiter","limGain":7,"cpKey":"Ch 1","cpThresh":-26,"cpRatio":4,"cpRelease":.07},None),
 ("Signal Stab","Techno Kit",{"level":92,"pan":12,"fx1":"Echo","echoSync":"1/8.","echoSend":42,"echoFeedback":52,"fx2":"Reverb","reverbSend":34},
   ["1 Tom -7 80 0 0 @/DnB Shots/Rave Stab Cm","2 Cymbal 0 70 0 0 @/DnB Shots/Dark Clank","3 Cymbal 0 60 0 0 @/DnB Shots/Reverse Swell"]),
 ("Deep Water","Drift",{"level":62,"cutoff":1100,"reverbSend":55},None),
],{
 "beat":(1,2,2,two+off(two2,4)),"fill":(1,1,1,fillk),"roll":(1,4,4,roll),"hats":(1,1,1,hats),"ride":(1,1,1,ride+[]),
 "mule":(2,2,2,chop([0,1,2,3,4,5,6,7,0,1,2,3,5,5,6,7])),"mule2":(2,2,2,chop([0,1,2,7,4,5,2,3,0,0,2,3,4,1,6,6])),
 "sub":(3,4,4,sub),"sub2":(3,4,4,sub2),"gr":(4,4,4,gr),"gr2":(4,4,4,gr2),
 "stab":(5,4,4,[(1.5,1,36,104),(8.5,1,36,84)]),"fx":(5,2,2,[(0,1,37,112)]),"swell":(5,1,1,[(4-swell(174),1,38,104)]),
 "pad":(6,8,8,[(0,15.5,53,84),(0,15.5,60,70),(16,15.5,49,84),(16,15.5,56,72)]),"crash":(1,1,1,[(0,1,49,100)]),
},[
 ("pad",1,16),("fx",1,2),("stab",1,16),("hats",5,10),("mule",9,6),("roll",13,4),("swell",16,1),
 ("crash",17,1),("fx",17,2),("beat",17,7),("fill",24,1),("beat",25,7),("fill",32,1),("hats",17,16),("sub",17,16),("gr",21,12),("mule",25,8),
 ("beat",33,7),("fill",40,1),("ride",33,8),("mule2",33,8),("sub2",33,8),("gr2",33,8),
 ("fx",41,2),("pad",41,16),("stab",41,12),("hats",45,8),("mule",49,4),("roll",53,4),("swell",56,1),
 ("crash",57,1),("fx",57,2),("beat",57,7),("fill",64,1),("beat",65,7),("fill",72,1),("hats",57,8),("ride",65,8),("mule2",57,16),("sub",57,8),("sub2",65,8),("gr",57,8),("gr2",65,8),
 ("beat",73,7),("fill",80,1),("hats",73,8),("sub",73,8),("stab",73,8),("mule",73,8),("fx",81,2),("pad",81,4)])

# ---------------------------------------------------------------- 2. jungle: Amen chops, 808 slides, rave stabs, A minor, 166
# pads 1-8 the eighths of the break; 9 and 10 its snare lower; 11-16 the break's second half
A=chop
am1=A([0,1,2,3,4,5,6,7])+off(A([0,1,2,3,4,5,10,7]),4)
am2=A([0,1,2,0,1,5,6,7])+off(A([0,2,1,2,0,5,6,3]),4)
am3=A([0,1,2,3,0,2,5,2])+off(A([5,1,2,7,4,2]),4)+[(7+i*.25,.25,38,70+14*i) for i in range(4)]
am4=A([0,1,6,3,4,5])+[(3,.25,38,112),(3.25,.25,38,80),(3.5,.5,44,112)]+off(A([0,1,2,3,5,5]),4)+[(7,.5,44,112),(7.5,.5,45,118)]
amf=[(i*.25,.25,38,50+5*i) for i in range(8)]+[(2+i*.125,.125,38,70+5*i) for i in range(4)]+[(2.5,.5,44,108),(3,.5,45,116),(3.5,.5,45,120)]
a=33
s1=[(0,2.6,a,114),(2.5,.9,a+3,104),(4,1.9,a,110),(6,1.8,a-5,108),(8,2.6,a,114),(10.5,1.4,a+7,104),(12,1.6,a+5,110),(13.5,2.2,a+3,106)]
s2=[(0,3.6,a-4,114),(4,3.4,a-2,110),(8,1.4,a,114),(9.5,1.1,a,98),(10.5,3.2,a+3,108),(14,1.9,a-5,110)]
org=[(.5+i,.18,k,92) for i in range(4) for k in (57,60,64)]
org2=[(.5+i,.18,k,92) for i in range(4) for k in (53,57,60)]
song("Tower Block Tiger","Ragga jungle in A minor: chopped Amen breaks, a sliding 808 sub, rave stabs through a dub echo and an organ skank for the breakdown.",166,[
 ("Tiger Amen","Techno Kit",{"level":118,"fx1":"Distortion","drvAmt":18,"drvTone":11000,"fx2":"Compressor","cpThresh":-16,"cpRatio":3,"cpAttack":.012,"cpGain":3},
   slices("amen",K+"Tiger/Amen",["Kick","Kick","Snare","Hat","Hat","Kick","Snare","Hat","Snare","Snare","Snare"],tune={9:-3,10:-6})+["12 Cymbal 0 60"]),
 ("Yard Sub","defaults",{"level":106,"play":"Legato","glide":.09,"o1Wave":"Sine","o2Wave":"Sine","o2Oct":"+1","o2Level":14,"attack":.004,"decay":1.6,"sustain":55,"release":.12,"filterType":"Off","e1Decay":.04,"m2Src":"Env 1","m2Dst":"Pitch","m2Amt":24,"fold":14,"fx1":"Distortion","drvAmt":34,"drvTone":2200},None),
 ("Rave Stab","Techno Kit",{"level":92,"pan":-10,"fx1":"EQ","eqLow":-5,"eqHigh":2,"fx2":"Echo","echoSync":"1/8.","echoSend":36,"echoFeedback":48,"fx3":"Reverb","reverbSend":22},
   ["1 Tom -3 92 0 1 @/DnB Shots/Rave Stab Cm","2 Tom 2 92 0 1 @/DnB Shots/Rave Stab Cm"]),
 ("Organ Skank","Perc Organ",{"level":96,"pan":16,"fx1":"Filter","fltType":"High-pass","fltCut":320,"fx2":"Echo","echoSync":"1/8.","echoSend":30,"echoFeedback":45,"fx3":"Reverb","reverbSend":26},None),
 ("Sound System","Techno Kit",{"level":105,"fx3":"Limiter","limGain":7,"fx1":"Echo","echoSync":"1/4.","echoSend":44,"echoFeedback":56,"fx2":"Reverb","reverbSend":24},
   ["1 Cowbell 0 84 0 0 @/DnB Shots/Jungle Hey","2 Cymbal 0 66 0 0 @/DnB Shots/Spinback","3 Cymbal 0 66 0 0 @/DnB Shots/Siren A"]),
 ("Night Strings","Strings",{"level":52,"cutoff":1500,"reverbSend":45},None),
],{
 "a1":(1,2,2,am1),"a2":(1,2,2,am2),"a3":(1,2,2,am3),"a4":(1,2,2,am4),"af":(1,1,1,amf),"crash":(1,1,1,[(0,1,47,110)]),
 "s1":(2,4,4,s1),"s2":(2,4,4,s2),
 "st":(3,4,4,[(0,.4,36,112),(.75,.4,36,92),(1.5,.4,36,104),(6.5,.4,37,104),(8,.4,36,112),(8.75,.4,36,92),(9.5,.4,37,108),(14.5,.4,36,96)]),
 "st2":(3,4,4,[(1.5,.4,36,92),(9.5,.4,37,84)]),
 "org":(4,4,4,org+off(org,4)+off(org2,8)+off([(b,l,k,v) for b,l,k,v in org2],12,2)),
 "shout":(5,4,4,[(3.5,.5,36,112)]),"spin":(5,1,1,[(2,1,37,110)]),"siren":(5,4,4,[(0,1,38,100)]),
 "pad":(6,8,8,[(0,15.5,57,86),(0,15.5,64,74),(16,15.5,53,86),(16,15.5,60,74)]),
},[
 ("pad",1,16),("siren",1,4),("org",1,8),("st2",5,4),("a1",9,7),("af",16,1),("shout",9,4),("siren",13,4),
 ("crash",17,1) if 0 else ("st",17,8),("a1",17,4),("a2",21,4),("a1",25,4),("a3",29,3),("af",32,1),("s1",17,16),("shout",29,4),
 ("a2",33,4),("a4",37,4),("a2",41,4),("a3",45,3),("s2",33,8),("s1",41,8),("st2",33,8),("st",41,7),("spin",48,1),
 ("org",49,16),("s1",49,8),("pad",57,8),("siren",53,4),("shout",57,4),("a1",57,7),("af",64,1),
 ("a4",65,4),("a2",69,4),("a3",73,4),("a4",77,3),("af",80,1),("s2",65,8),("s1",73,8),("st",65,16),("shout",65,4),("siren",77,4),
 ("pad",81,4),("org",81,4),("spin",81,1)])

# ---------------------------------------------------------------- 3. liquid: Think break, upright bass, Rhodes, G major, 172
b=31
ch={"C":(52,55,59,62),"B":(50,54,57,62),"E":(50,55,59,66),"D":(54,57,59,64)}   # Cmaj9, Bm7, Em9, D6/9 (roots in the bass)
def keys(rh): return [(4*i+t,l,k,v-(0 if j else 6)) for i,c in enumerate("CBED") for t,l,v in rh for j,k in enumerate(ch[c])]
k1=keys([(0,1.2,88),(1.5,.35,70),(2.75,1.1,80)])
k2=keys([(.5,2.9,80)])
def bl(r,n): return [(0,1.1,r,110),(1.5,.35,r,86),(2.5,.6,r+7 if r+7<44 else r-5,98),(3.5,.4,n,90)]
ba=bl(36,37)+off(bl(35,33),4)+off(bl(28,31),8)+off(bl(38,37),12)
bb=[(0,2.3,36,110),(2.5,1.2,43,92),(4,2.3,35,110),(6.5,1.2,38,92),(8,2.3,28,112),(10.5,1.2,35,94),(12,1.3,38,108),(13.5,.9,42,92),(14.5,1.2,45,98)]
le=[(1,.9,71,92),(2,.45,74,84),(2.5,1.9,79,104),(5,.45,78,90),(5.5,.45,76,84),(6,1.8,74,98),(9,.9,71,88),(10,.45,74,86),(10.5,2.2,76,104),(13.5,.45,74,84),(14,1.6,69,94)]
le2=[(0,1.9,83,104),(2,.9,81,92),(3,2.4,78,98),(6.5,.45,76,80),(7,.9,74,86),(8,2.9,79,104),(11,.45,78,84),(11.5,.45,76,84),(12,3.2,76,100)]
th1=A([0,1,2,3,4,5,6,7]); th2=A([0,1,2,5,4,5,6,3]); th3=A([0,1,2,3,0,5,6,6])
kt=[(0,.1,44,118),(1,.1,45,112),(2.5,.1,44,108),(3,.1,45,114)]
fl=A([0,1,2,3])+[(2,.25,38,90),(2.25,.25,38,70),(2.5,.5,41,104),(3,.5,42,110),(3.5,.5,42,90)]
song("Paper Boats at Dawn","Liquid drum and bass in G major: a light chopped funk break, upright bass, warm electric piano and a whistled tune, with a few sung notes.",172,[
 ("River Break","Techno Kit",{"level":108,"fx1":"Compressor","cpThresh":-18,"cpRatio":3,"cpAttack":.01,"cpGain":3,"fx2":"Reverb","reverbSend":9},
   slices("think",K+"Boats/Think",["Kick","Hat","Snare","Hat","Hat","Kick","Snare","Hat"],most=88)+["9 Kick 0 74 0 0 40 40 0 @Sequential Drumtraks/Drumtraks Kick 1","10 Snare 0 66 0 0 50 50 0 @Sequential Drumtraks/Drumtraks Snare 1","14 Cymbal 0 46 1.2"]),
 ("Upright","String Bass",{"level":112,"play":"Mono","plDecay":1.6,"plDamp":36,"plTone":42,"fx1":"EQ","eqLow":3,"eqMid":3,"eqMidHz":700,"fx2":"Limiter","limGain":9},None),
 ("Dawn Rhodes","Tape Keys",{"level":92,"pan":-8,"fx1":"Chorus","choMix":30,"fx2":"Reverb","reverbSend":30},None),
 ("Whistle","defaults",{"level":88,"pan":8,"play":"Legato","glide":.05,"o1Wave":"Sine","o2Wave":"Triangle","o2Level":34,"noise":3,"attack":.03,"decay":.5,"sustain":80,"release":.18,"filterType":"LP 12","cutoff":5200,"l1Wave":"Sine","l1Rate":5.4,"l1Key":"Each note","l1Fade":.35,"m2Src":"LFO 1","m2Dst":"Pitch","m2Amt":7,"fx1":"Echo","echoSync":"1/8.","echoSend":30,"echoFeedback":38,"fx2":"Reverb","reverbSend":38},None),
 ("Far Voices","Techno Kit",{"level":105,"fx3":"Limiter","limGain":8,"pan":-14,"fx1":"Echo","echoSync":"1/4.","echoSend":42,"echoFeedback":48,"fx2":"Reverb","reverbSend":44},
   ["1 Tom 2 78 0 0 @/DnB Shots/Liquid Ahh","2 Tom 0 74 0 0 @/DnB Shots/Liquid Yeah","3 Cymbal 0 56 0 0 @/DnB Shots/Reverse Swell","4 Tom 4 66 0 0 @/DnB Shots/Piano Cm7"]),
 ("Mist","Strings",{"level":56,"cutoff":1700,"reverbSend":50},None),
],{
 "t1":(1,2,2,th1+off(th2,4)+kt+off(kt,4)),"t0":(1,2,2,th1+off(th2,4)),"t2":(1,2,2,th1+off(th3,4)+kt+off(kt,4)),"tf":(1,1,1,fl),"crash":(1,1,1,[(0,1,49,90)]),
 "ba":(2,4,4,ba),"bb":(2,4,4,bb),"k1":(3,4,4,k1),"k2":(3,4,4,k2),"le":(4,4,4,le),"le2":(4,4,4,le2),
 "v":(5,8,8,[(3,1,36,100),(18.5,1,37,92),(9.5,1,39,84),(25.5,1,39,76)]),"sw":(5,1,1,[(4-swell(172),1,38,92)]),
 "mi":(6,4,4,[(0,7.8,67,76),(0,3.8,59,70),(4,3.8,62,70),(8,7.6,66,76),(8,3.8,59,70),(12,3.6,57,70)]),
},[
 ("k2",1,8),("mi",1,8),("v",1,8),("t0",5,3),("sw",8,1),
 ("crash",9,1),("t0",9,8),("k1",9,8),("bb",9,7),("tf",16,1) if 0 else ("bb",16,1),
 ("t1",17,7),("tf",24,1),("t1",25,7),("tf",32,1),("ba",17,16),("k1",17,16),("le",25,8),
 ("t2",33,7),("tf",40,1),("bb",33,8),("k2",33,8),("le2",33,8),("mi",33,8),
 ("k2",41,8),("mi",41,8),("v",41,8),("le",45,4),("t0",45,3),("sw",48,1),
 ("crash",49,1) ,("t1",50,6),("tf",56,1),("t2",57,7),("tf",64,1),("ba",49,8),("bb",57,8),("k1",49,16),("le",49,8),("le2",57,8),("v",49,8),("mi",57,8),
 ("t1",65,7),("tf",72,1),("ba",65,8),("k2",65,8),("v",65,8),("t0",73,4),("bb",73,4),("k2",73,5),("mi",73,5)])

import build,wave
for n in ("undertow-engine","tower-block-tiger","paper-boats-at-dawn"):
    d=json.loads((R/"songs"/(n+".json")).read_text()); tot=0; miss=[]
    for c in d["channels"]:
        for f in build.kit_hits(c.get("kit","")).values():
            p=ALL/(f+".wav"); assert len(f)<72
            if p.exists():
                with wave.open(str(p)) as w: tot+=2*min(w.getnframes(),int(1.2*w.getframerate()))
            else: miss.append(f)
    print(n,"PSRAM for its card sounds",tot//1024,"KB (limit about 512 before the last one); missing:",len(miss),miss[:2])
