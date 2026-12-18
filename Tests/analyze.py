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

# ---- stress
L,R=load("stress"); check("stress test finite & bounded (fb 0.95, max modulation, formant, curve)",np.all(np.isfinite(L)) and np.max(np.abs(L))<=8.0,f"peak {np.max(np.abs(L)):.2f}, rms tail {np.sqrt(np.mean(L[-sr//2:]**2)):.4f}")
print("ALL PASS" if ok else "SOME FAILED")
