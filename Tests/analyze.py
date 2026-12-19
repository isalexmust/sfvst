import numpy as np
sr=48000
def load(name):
    a=np.fromfile(f"/tmp/{name}.f32",dtype=np.float32); n=len(a)//2
    return a[:n],a[n:]
def peak(x, lo=0.5, hi=None):
    x=x[int(lo*sr):(int(hi*sr) if hi else None)]; w=np.hanning(len(x)); S=np.abs(np.fft.rfft(x*w)); f=np.fft.rfftfreq(len(x),1/sr)
    i=np.argmax(S); return f[i], 20*np.log10(S[i]/ (np.sum(w)/2)+1e-12), S, f
def level_at(S,f,hz,bw=30):
    m=(f>hz-bw)&(f<hz+bw); return 20*np.log10(S[m].max()/ (S.max())+1e-12)
ok=True
def check(label,cond,info=""):
    global ok; ok&=bool(cond); print(("PASS " if cond else "FAIL ")+label, info)

LAT=int(open("/tmp/latency.txt").read().split()[0])

# ---- frequency shifter
L,R=load("fs_up300"); fp,_,S,f=peak(L); check("freq shift +300 Hz: 1000 -> 1300",abs(fp-1300)<3,f"peak {fp:.1f} Hz; image@700: {level_at(S,f,700):.1f} dB")
L,R=load("fs_dn300"); fp,_,S,f=peak(L); check("freq shift -300 Hz: 1000 -> 700",abs(fp-700)<3,f"peak {fp:.1f} Hz; image@1300: {level_at(S,f,1300):.1f} dB")
L,R=load("fs_spread"); fl,_,_,_=peak(L); fr,_,_,_=peak(R); check("stereo spread: L +100 / R -100",abs(fl-1100)<3 and abs(fr-900)<3,f"L {fl:.1f} Hz, R {fr:.1f} Hz")

# ---- pitch shifter
for name,exp in [("ps_up12",880),("ps_dn12",220),("ps_up7",440*2**(7/12))]:
    L,R=load(name); fp,_,S,f=peak(L); check(f"pitch shift {name}: -> {exp:.1f} Hz",abs(fp-exp)<exp*0.01,f"peak {fp:.1f} Hz")
L,R=load("ps_up12_g30"); x=L[sr//2:]; S=np.abs(np.fft.rfft(x*np.hanning(len(x))))**2; f=np.fft.rfftfreq(len(x),1/sr)
frac=S[(f>880-100)&(f<880+100)].sum()/S.sum(); check("pitch shift +12 st, 30 ms grain (non-integer periods): energy near 880 Hz",frac>0.9,f"{frac*100:.1f}% of energy within +-100 Hz")

# ---- latency + transparency
L,R=load("impulse"); pk=int(np.argmax(np.abs(L))); check("reported latency matches the real impulse delay",pk-1000==LAT,f"reported {LAT}, measured {pk-1000}, peak {L[pk]:.3f}")
L,R=load("bypass"); a=np.sin(2*np.pi*440*np.arange(len(L))/sr)*0.5; b=np.sin(2*np.pi*660*np.arange(len(L))/sr)*0.5
err=max(np.max(np.abs(L[LAT+100:]-a[100:len(L)-LAT])),np.max(np.abs(R[LAT+100:]-b[100:len(L)-LAT])))
check("bypass is transparent (delayed by the reported latency)",err<1e-4,f"max err {err:.2e}")

# ---- echo on/off
L,R=load("echo_off"); L0,R0=load("bypass"); check("echo OFF equals bypass even with echo=100% and feedback=90%",np.max(np.abs(L-L0))<1e-5,f"max diff {np.max(np.abs(L-L0)):.2e}")
L,R=load("echo_on"); seg=lambda a,b: np.sqrt(np.mean(L[int(a*sr):int(b*sr)]**2))
rep=seg(0.30+LAT/sr+0.02,0.30+LAT/sr+0.08); gap=seg(0.30+LAT/sr+0.2,0.30+LAT/sr+0.25)
check("echo ON produces repeats",rep>0.1 and gap<0.01,f"repeat rms {rep:.3f}, gap rms {gap:.4f}")

# ---- width
Lw,Rw=load("width0"); check("width 0% -> mono",np.max(np.abs(Lw-Rw))<1e-5,f"max |L-R| {np.max(np.abs(Lw-Rw)):.2e}")
L1,R1=load("bypass"); Lw,Rw=load("width150")
s1=0.5*(L1-R1); sw=0.5*(Lw-Rw); m1=0.5*(L1+R1); mw=0.5*(Lw+Rw)
check("width 150%: side x1.5, mid unchanged",np.max(np.abs(sw-1.5*s1))<1e-5 and np.max(np.abs(mw-m1))<1e-5,f"side err {np.max(np.abs(sw-1.5*s1)):.1e}")

# ---- formant shifter
src=np.fromfile("/tmp/fm_src.f32",dtype=np.float32)
def f0_of(x):
    x=x[sr:sr+sr]; ac=np.correlate(x,x,'full')[len(x)-1:]; lo,hi=int(sr/400),int(sr/50); return sr/(lo+np.argmax(ac[lo:hi]))
def env_peak(x):
    x=x[sr:sr+sr]; S=np.abs(np.fft.rfft(x*np.hanning(len(x)))); f=np.fft.rfftfreq(len(x),1/sr)
    k=int(60/(f[1])); sm=np.convolve(S,np.ones(k)/k,'same'); m=(f>150)&(f<4000); return f[m][np.argmax(sm[m])]
ref_peak=env_peak(load("fm_ref")[0]); 
check("synthetic voice: resonance near 800 Hz (reference)",abs(ref_peak-800)<150,f"{ref_peak:.0f} Hz")
Lz,_=load("fm_0"); check("formant shift 0 st leaves the voice untouched",abs(env_peak(Lz)-ref_peak)<60 and abs(f0_of(Lz)-100)<1.5,f"peak {env_peak(Lz):.0f} Hz, f0 {f0_of(Lz):.1f} Hz")
Lu,_=load("fm_up"); pu=env_peak(Lu); check("formant +12 st: resonance moves up ~1 octave, pitch stays",1.5<pu/ref_peak<2.5 and abs(f0_of(Lu)-100)<2,f"peak {ref_peak:.0f} -> {pu:.0f} Hz, f0 {f0_of(Lu):.1f} Hz")
Ld,_=load("fm_dn"); pd=env_peak(Ld); check("formant -12 st: resonance moves down ~1 octave, pitch stays",0.35<pd/ref_peak<0.65 and abs(f0_of(Ld)-100)<2,f"peak {ref_peak:.0f} -> {pd:.0f} Hz, f0 {f0_of(Ld):.1f} Hz")

# ---- drawable curve
L,R=load("curve_loop"); fp,_,_,_=peak(L); check("curve (loop, constant +1, ->pitch 12 st) acts as +12 st",abs(fp-880)<9,f"peak {fp:.1f} Hz")
L,R=load("curve_trig")
fp_early,_,_,_=peak(L,lo=1.02,hi=1.45)   # tone present, trigger has fired -> shifted
fp_late,_,_,_=peak(L,lo=3.2,hi=3.8)
check("curve (trigger mode) fires when the input crosses the threshold",abs(fp_early-880)<12,f"after trigger peak {fp_early:.1f} Hz")
check("curve (trigger mode) returns to neutral after the curve ends",abs(fp_late-440)<6,f"late peak {fp_late:.1f} Hz")


# ---- section on/off + bypass
L,R=load("bypass_on"); ref=np.sin(2*np.pi*440*np.arange(len(L))/sr)*0.5; refd=np.concatenate([np.zeros(LAT),ref])[:len(L)]
err=np.max(np.abs(L[int(0.3*sr):]-refd[int(0.3*sr):])); check("global bypass: heavy processing -> latency-aligned dry signal",err<1e-4,f"max err {err:.2e}")
def band(x,hz,lo=0.5,hi=1.9,bw=40):
    x=x[int(lo*sr):int(hi*sr)]; S=np.abs(np.fft.rfft(x*np.hanning(len(x))))**2; f=np.fft.rfftfreq(len(x),1/sr); return S[(f>hz-bw)&(f<hz+bw)].sum()/S.sum()
L,_=load("lfo1_on");  e13,e7,e10=band(L,1300),band(L,700),band(L,1000); check("LFO 1 on: square LFO splits the tone to 700/1300 Hz",e13>0.25 and e7>0.25 and e10<0.1,f"1300:{e13:.2f} 700:{e7:.2f} 1000:{e10:.2f}")
L,_=load("lfo1_off"); e10=band(L,1000); check("LFO 1 off: no modulation (tone stays at 1000 Hz)",e10>0.9,f"1000:{e10:.2f}")
L,_=load("env_on");  e10=band(L,1000); check("envelope follower on: modulates the freq shifter",e10<0.5,f"1000:{e10:.2f}")
L,_=load("env_off"); e10=band(L,1000); check("envelope follower off: no modulation",e10>0.9,f"1000:{e10:.2f}")
L,_=load("curve_off"); fp,_,_,_=peak(L); check("curve section off: no modulation (peak stays 440 Hz)",abs(fp-440)<6,f"peak {fp:.1f} Hz")

# ---- slot polarity mapping
rows=[l.split() for l in open("/tmp/modmap.txt")]; good=True
for bip,pol,v,m in rows:
    bip=int(bip);pol=int(pol);v=float(v);m=float(m)
    if bip:   exp={0:v,1:0.5*(v+1),2:-0.5*(v+1)}[pol]
    else:     exp={0:2*v-1,1:v,2:-v}[pol]
    good&=abs(exp-m)<1e-3
check("slot polarity: bipolar swings +/-, unipolar+ only up, unipolar- only down",good,f"{len(rows)} cases")


# ---- formant range +-24 st
Lu24,_=load("fm_up24"); pu24=env_peak(Lu24); check("formant +24 st: resonance moves up ~2 octaves, pitch stays",3.0<pu24/ref_peak<5.0 and abs(f0_of(Lu24)-100)<2,f"peak {ref_peak:.0f} -> {pu24:.0f} Hz, f0 {f0_of(Lu24):.1f} Hz")
Ld24,_=load("fm_dn24"); pd24=env_peak(Ld24); check("formant -24 st: resonance moves down ~2 octaves, pitch stays",0.15<pd24/ref_peak<0.40 and abs(f0_of(Ld24)-100)<2,f"peak {ref_peak:.0f} -> {pd24:.0f} Hz, f0 {f0_of(Ld24):.1f} Hz")

# ---- reorderable chain
Lpf,_=load("chain_pf"); Lfp,_=load("chain_fp"); fpf,_,_,_=peak(Lpf); ffp,_,_,_=peak(Lfp)
check("chain order pitch -> freq: 440 Hz -> 880 -> 1040 Hz",abs(fpf-1040)<8,f"peak {fpf:.1f} Hz")
check("chain order freq -> pitch: 440 Hz -> 600 -> 1200 Hz",abs(ffp-1200)<10,f"peak {ffp:.1f} Hz")

# ---- character profiles
def psd_db(x,lo,hi):
    x=x[sr//2:sr//2+sr]; S=np.abs(np.fft.rfft(x*np.hanning(len(x))))**2; f=np.fft.rfftfreq(len(x),1/sr); m=(f>=lo)&(f<hi); return 10*np.log10(S[m].mean()+1e-20)
ref,_=load("char_ref"); tel,_=load("char_tel"); bot,_=load("char_bottle"); ogr,_=load("char_ogre")
d=lambda x,lo,hi: psd_db(x,lo,hi)-psd_db(ref,lo,hi)
check("profile Telephone: lows and highs cut, mids kept",d(tel,60,200)<-10 and d(tel,6000,12000)<-10 and d(tel,800,1400)>-3,f"60-200 Hz {d(tel,60,200):+.1f} dB | 1 kHz {d(tel,800,1400):+.1f} dB | 6-12k {d(tel,6000,12000):+.1f} dB")
check("profile Bottle: resonance near 320 Hz lifted vs the rest",d(bot,290,350)-d(bot,1500,2500)>6,f"320 Hz {d(bot,290,350):+.1f} dB vs 2 kHz {d(bot,1500,2500):+.1f} dB")
check("profile Ogre (50 %): dark, low-mid emphasis",d(ogr,150,250)-d(ogr,5000,8000)>3,f"200 Hz {d(ogr,150,250):+.1f} dB vs 6k {d(ogr,5000,8000):+.1f} dB")
def xcorr_lag(a,b):
    a=a[sr//2:sr//2+sr*1]; b=b[sr//2:sr//2+sr*1]; n=len(a); A=np.fft.rfft(a,2*n); B=np.fft.rfft(b,2*n); c=np.fft.irfft(A*np.conj(B)); k=np.argmax(np.abs(c)); return k if k<n else k-2*n
check("profiles are zero-phase: no extra delay vs the unprofiled signal",abs(xcorr_lag(tel,ref))<=1 and abs(xcorr_lag(bot,ref))<=1,f"lags {xcorr_lag(tel,ref)}, {xcorr_lag(bot,ref)} samples")
rows=[l.split() for l in open("/tmp/profiles.txt")]; lo=min(float(r[-2]) for r in rows); hi=max(float(r[-1]) for r in rows)
check(f"all {len(rows)} profiles: gains within -30..+18 dB and finite",lo>=-30.001 and hi<=18.001,f"min {lo:.1f} dB, max {hi:.1f} dB")

# ---- grit
def thd(x):
    x=x[sr:sr+sr]; S=np.abs(np.fft.rfft(x*np.hanning(len(x))))**2; f=np.fft.rfftfreq(len(x),1/sr)
    fund=S[(f>200)&(f<240)].sum(); return (S[(f>240)].sum())/(fund+1e-20), np.sqrt(np.mean(x**2))
g0,r0=thd(load("grit_0")[0]); g3,r3=thd(load("grit_30")[0]); g6,r6=thd(load("grit_60")[0]); g10,r10=thd(load("grit_100")[0])
check("grit 0 %: clean",g0<1e-4,f"distortion {g0:.1e}")
check("grit: distortion grows with the knob",g0<g3<g6<g10,f"{g3:.3f} < {g6:.3f} < {g10:.3f}")
check("grit: level stays usable (+-9 dB of the input)",all(0.35*0.3<r<2.8*0.3 for r in (r3,r6,r10)),f"rms {r3:.3f} / {r6:.3f} / {r10:.3f} (input 0.212)")

# ---- cut filters
nz,_=load("cut_ref")
def att(name,hz,bw=0.06):
    x,_=load(name); return psd_db(x,hz*(1-bw),hz*(1+bw))-psd_db(nz,hz*(1-bw),hz*(1+bw))
for sl,exp in enumerate([12,24,36,48,72,96]):
    got1=att(f"lowcut_{sl}",500); got2=att(f"lowcut_{sl}",250)
    two=abs((got2-got1)+exp)<3 if exp<=48 else got2<got1-20       # beyond ~100 dB the float noise floor takes over
    check(f"low cut {exp} dB/oct (1 kHz): -{exp} dB one octave below, steeper below",abs(got1+exp)<3 and two,f"{got1:.1f} dB, {got2:.1f} dB")
c=att("lowcut_0",1000); check("low cut: -3 dB at the cutoff",abs(c+3)<1.2,f"{c:.1f} dB")
bw=att("lowcut_6",500); check("low cut brickwall: >90 dB down one octave below the cutoff",bw<-90,f"{bw:.1f} dB")
bwp=att("lowcut_6",1150); check("low cut brickwall: passband intact right above the cutoff",abs(bwp)<1.0,f"{bwp:.1f} dB")
h12=att("highcut_0",16000); h24=att("highcut_1",16000); hb=att("highcut_6",16000)
check("high cut 12 / 24 dB/oct and brickwall (8 kHz): attenuation one octave above",h12<-10 and h24<-22 and hb<-80,f"{h12:.1f} / {h24:.1f} / {hb:.1f} dB")
m=att("cut_mix50",250); check("filter mix 50 %: stopband only -6 dB",abs(m+6)<1.5,f"{m:.1f} dB")
x,_=load("cut_extreme"); check("brickwall at 25 Hz / 21 kHz is stable (finite)",np.all(np.isfinite(x)) and np.max(np.abs(x))<8)

# ---- tempo delay (impulse at sample 1000, echo level 1)
def echo_pos(name):
    x,_=load(name); x=np.abs(x); x[:1000+LAT-50]=0; idx=np.where(x>0.25)[0]
    groups=[]
    for i in idx:
        if not groups or i-groups[-1][-1]>200: groups.append([i])
        else: groups[-1].append(i)
    return [g[int(np.argmax(x[g]))] for g in groups]
for name,ms in [("dly_ms",250),("dly_note4",500),("dly_dot4",750),("dly_trip4",1000/3),("dly_note8",250),("dly_note1",2000)]:
    pos=echo_pos(name); want=1000+LAT+round(ms*sr/1000)
    check(f"delay {name} at 120 bpm: echo {ms:.1f} ms after the direct sound",len(pos)>=2 and abs(pos[1]-want)<=3 and abs(pos[0]-(1000+LAT))<=2,f"direct {pos[0] if pos else None}, echo {pos[1] if len(pos)>1 else None}, wanted {want}")
x,_=load("dly_retime"); ax=np.abs(x); ax[:3*sr+LAT-50]=0; idx=np.where(ax>0.25)[0]
groups=[]
for i in idx:
    if not groups or i-groups[-1][-1]>200: groups.append([i])
    else: groups[-1].append(i)
pk=[g[int(np.argmax(ax[g]))] for g in groups]
# direct sound sits at 3*sr+LAT; the echo should follow exactly 500 ms (24000 samples) later, with no stall left over from the retime
wantr=3*sr+LAT+24000
check("delay time changed while running settles exactly (no float stall)",len(pk)>=2 and abs(pk[1]-wantr)<=1,f"echo at {pk[1] if len(pk)>1 else None}, wanted {wantr}")
for name in ["dly_fb","dly_fb_first"]:
    pos=echo_pos(name); D=round(0.5*sr)
    sp=[pos[i+1]-pos[i] for i in range(len(pos)-1)]
    check(f"feedback repeats stay on the grid ({name})",len(pos)>=4 and all(abs(s-D)<=3 for s in sp[:4]),f"spacings {sp[:4]} (want {D})")

# ---- per-module mix
def pw(x,hz,bw=15):
    x=x[sr//2:sr//2+sr]; S=np.abs(np.fft.rfft(x*np.hanning(len(x))))**2; f=np.fft.rfftfreq(len(x),1/sr); return S[(f>hz-bw)&(f<hz+bw)].sum()
x,_=load("freq_mix50"); p0,p1=pw(x,1000),pw(x,1300); check("freq shift mix 50 %: dry and shifted tone equally strong",abs(10*np.log10(p0/p1))<1.0,f"1000 Hz {10*np.log10(p0):.1f} dB, 1300 Hz {10*np.log10(p1):.1f} dB")
x,_=load("pitch_mix0"); f0_,_,_,_=peak(x); check("pitch mix 0 %: only the dry tone",abs(f0_-440)<4 and pw(x,880)/pw(x,440)<1e-4,f"peak {f0_:.1f} Hz")
x,_=load("form_mix0"); a_=np.sin(2*np.pi*440*np.arange(len(x))/sr)*0.5; ad=np.concatenate([np.zeros(LAT),a_])[:len(x)]
check("formant mix 0 % (grit + profile maxed): latency-aligned dry",np.max(np.abs(x[LAT+2000:]-ad[LAT+2000:]))<2e-3,f"max err {np.max(np.abs(x[LAT+2000:]-ad[LAT+2000:])):.1e}")

# ---- everything at once
for o in range(3):
    x,_=load(f"stress_all{o}"); check(f"all modules on, brickwall filters, shuffled order #{o}: finite and bounded",np.all(np.isfinite(x)) and np.max(np.abs(x))<=8.0,f"peak {np.max(np.abs(x)):.2f}")

# ---- stress
L,R=load("stress"); check("stress test finite & bounded (fb 0.95, max modulation, formant, curve)",np.all(np.isfinite(L)) and np.max(np.abs(L))<=8.0,f"peak {np.max(np.abs(L)):.2f}, rms tail {np.sqrt(np.mean(L[-sr//2:]**2)):.4f}")
print("ALL PASS" if ok else "SOME FAILED")
