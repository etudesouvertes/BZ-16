import sys, time, numpy as np
sys.path.insert(0, "rebar")
from bundle import *
P=shapes((np.arange(4000)+.5)/4000,40); G=P.T@P/4000; print("orth err",abs(G-np.eye(42)).max(), "ends",P[0,2:6],P[-1,2:6],P[-1,-3:])
print(freqs(4,2,.016)*[1,1,1,1])
def bands(x,sr=44100):
    X=abs(np.fft.rfft(x))**2; f=np.fft.rfftfreq(len(x),1/sr); return [10*np.log10(X[(f>=a)&(f<b)].sum()+1e-30) for a,b in((50,300),(300,1e3),(1e3,3e3),(3e3,8e3),(8e3,16e3))]
for mt in("hung","ground"):
    for n,t in((1,0),(3,0),(3,1),(7,0),(7,1)):
        for v in(.4,3.):
            t0=time.time(); o,i=simulate(n,mt,t,v,secs=3); el=time.time()-t0
            x=o.mean(1); r=np.array([np.sqrt((x[int(a*44100):int((a+.05)*44100)]**2).mean()) for a in(0,.1,.3,1,2.5)]); r=20*np.log10(r/r[0]+1e-9)
            b=np.array(bands(x)); e=i["energy"]
            print(f"{mt:6} {n} t{t} v{v} modes{i['modes']} pk{abs(o).max():.2e} contacts{i['contacts']:6d} Fpk{i['peak']:7.0f} imp{i['impulse']:.2f} Ehit{i['E0']:.3f} Emax{e.max():.3f}@{e.argmax()/44100:.3f} Eend{e[-1]:.1e} env{np.round(r).astype(int)} band{np.round(b-b.max()).astype(int)} {el:.1f}s")
