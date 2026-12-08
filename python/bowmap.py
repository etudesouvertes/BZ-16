import numpy as np, pickle, time
import synth as S, curved as C
from shell import shell_modes
from plate import mode_values
from bowctl import bow_sim2
BOW=np.array([0.112,0.03])
try:
    M=pickle.load(open('flat_modes_grid.pkl','rb'))
except FileNotFoundError:
    r=shell_modes(C.outline,C.height(C.PATTERNS['flat'][1]),40,max_area=0.06/5000)
    pts=C.INSIDE
    M=dict(raw=r['freqs'],grid=pts,gv=mode_values(r,pts),vb=mode_values(r,[BOW])[0],vp=mode_values(r,[C.PICKUP])[0])
    pickle.dump(M,open('flat_modes_grid.pkl','wb'))
SR=44100; OS=2; SRS=SR*OS
f=M['raw']*(S.BASE_F/M['raw'][0]); keep=f<SRS*0.3
w=2*np.pi*f[keep]; sig=S.decay_rate(f[keep]); phb=M['vb'][keep]; php=M['vp'][keep]
NM=w.size
def sim(Fb_level, vb_level, ramp, dur=3.0, seed=None, pht=None, ctouch=None, target=-1, setpoint=0, kp=0, ki=0, fbmin=0, fbmax=1e9, fb_profile=None, ctrl_vb=False, phb_override=None):
    n=int(dur*SRS); t=np.arange(n)/SRS
    vb=np.interp(t,[0,ramp,dur],[0,vb_level,vb_level])
    Fb=np.full(n,Fb_level) if fb_profile is None else fb_profile
    seed=np.zeros(NM) if seed is None else seed
    pht=np.zeros(NM) if pht is None else pht
    ctouch=np.zeros(n) if ctouch is None else ctouch
    pb=phb if phb_override is None else phb_override
    return bow_sim2(w,sig,pb,php,pht,Fb,vb,ctouch,seed,float(SRS),100.0,target,setpoint,kp,ki,fbmin,fbmax,int(0.01*SRS),ctrl_vb)
def classify(E):
    e=E[-10:].mean(0); tot=e.sum(); i=int(np.argmax(e)); return i, e[i]/tot, tot
if __name__=='__main__':
    t=time.time(); out,E,_=sim(4,0.25,0.2); print('one run',round(time.time()-t,2),'s', classify(E), 'f',round(f[classify(E)[0]],1))
    FB=np.round(np.geomspace(1,12,14),2); VB=[0.05,0.1,0.15,0.2,0.3,0.4,0.5]; RAMP=[0.1,0.2,0.3,0.4]
    res=np.zeros((len(FB),len(VB),len(RAMP),3))
    t=time.time()
    for a,Fb in enumerate(FB):
        for b,vb in enumerate(VB):
            for c,rp in enumerate(RAMP):
                _,E,_=sim(Fb,vb,rp); res[a,b,c]=classify(E)
    print('map',round(time.time()-t,1),'s')
    pickle.dump(dict(FB=FB,VB=VB,RAMP=RAMP,res=res,f=f[keep]),open('bowmap.pkl','wb'))
    tot=res[...,2]; print('energy quantiles',np.quantile(tot,[0,.1,.25,.5,.75,.9,1]))
