import numpy as np, pickle, time
import synth as S, curved as C
from shell import shell_modes
from plate import mode_values
from sustain import run_bow
from matplotlib.path import Path
BOW=np.array([0.112,0.03]); 
print('bow inside', Path(C.outline).contains_point(BOW))
data={}
for key in ['flat','dome','free']:
    h=C.height(C.PATTERNS[key][1]); r=shell_modes(C.outline,h,40,max_area=0.06/5000)
    v=mode_values(r,[BOW,C.PICKUP,C.STRIKE])
    data[key]=dict(f=r['freqs']*(S.BASE_F/273.0*0+S.BASE_F/r['freqs'][0]*0+1), raw=r['freqs'], vb=v[0],vp=v[1],vs=v[2])
pickle.dump(data,open('sustain_modes.pkl','wb'))
ref=None
sr=44100
for key in ['flat','dome']:
    d=data[key]; f=d['raw']*(S.BASE_F/data['flat']['raw'][0]); sig=S.decay_rate(f)
    for Fb in [0.3,1,3,10]:
        for vb in [0.05,0.2]:
            n=int(1.5*sr); t=time.time()
            y=run_bow(f,sig,d['vb'],d['vp'],np.full(n,Fb),np.full(n,vb))
            seg=y[-sr//2:]; sp=np.abs(np.fft.rfft(seg*np.hanning(len(seg)))); fr=np.fft.rfftfreq(len(seg),1/sr)
            pk=fr[np.argsort(sp)[-3:][::-1]]
            print(key,Fb,vb,'rms',f'{np.sqrt(np.mean(seg**2)):.2e}','peaks',np.round(pk),f'{time.time()-t:.1f}s')
