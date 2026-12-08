import numpy as np, pickle
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from matplotlib.colors import ListedColormap
from scipy.signal import resample_poly
import synth as S
from bowmap import sim, classify, M, f, keep, NM, SRS
from bowexp import touch_point
gv=M['gv'][:,keep]; grid=M['grid']
def bowpos(T):
    others=[j for j in range(NM) if j!=T and f[j]<3000]
    i=int(np.argmax(gv[:,T]**2/(gv[:,others]**2).mean(1))); return gv[i], grid[i]
def note(T,Fb,vb,ramp,dur=3.0,tail=1.0,seed=False,pi=False,pos=None,touch=False):
    n=int((dur+tail)*SRS); kw={}
    if seed: s=np.zeros(NM); s[T]=0.05; kw['seed']=s
    if pi: kw.update(target=T,setpoint=0.1,kp=0.5,ki=4.0,fbmin=0.5,fbmax=2.0,ctrl_vb=True)
    if touch: _,ph,_,_=touch_point(T); kw['pht']=ph; kw['ctouch']=np.r_[np.full(int(dur*SRS),40.0),np.zeros(n-int(dur*SRS))]
    fbp=np.r_[np.full(int(dur*SRS),Fb),np.zeros(n-int(dur*SRS))]
    out,E,_=sim(Fb,vb,ramp,dur+tail,fb_profile=fbp,phb_override=pos,**kw)
    i,frac,tot=classify(E[:int(dur*100)])
    return resample_poly(out,1,2), round(f[i]), np.sqrt(2*E[int(dur*100)-10:int(dur*100),i].mean())
info={}
# (a)(b) 境界上の動作点 (弓圧4, 弓速0.25) で4回弾く: 立ち上がり 0.1〜0.4秒
for name,kw in [('bowctl_none',{}),('bowctl_on',dict(seed=True,pi=True))]:
    parts=[];modes=[];amps=[]
    for rp in [0.1,0.2,0.3,0.4]:
        y,m,a=note(7,4.0,0.25,rp,dur=2.5,tail=0.7,**kw); parts.append(y); modes.append(m); amps.append(round(float(a),3))
    y=np.concatenate(parts); S.save(name,y); info[name]=dict(modes=modes,amps=amps)
# (c) モードを選んで弾く: 343 → 670 → 1227 → 484
plan=[(1,1.1,0.15,False,False),(3,2.6,0.2,True,False),(7,4.0,0.17,False,False),(2,1.5,0.15,True,True)]
y=np.zeros(int(9.5*44100)); got=[]
for k,(T,Fb,vb,move,touch) in enumerate(plan):
    pos=bowpos(T)[0] if move else None
    s,m,a=note(T,Fb,vb,0.2,dur=2.0,tail=1.2,seed=True,pi=True,pos=pos,touch=touch)
    i0=int(k*2.1*44100); y[i0:i0+len(s)]+=s[:len(y)-i0]; got.append(m)
S.save('bowctl_melody',y); info['melody_targets']=[round(f[p[0]]) for p in plan]; info['melody_got']=got
info['bowpos']={round(f[T]):np.round(bowpos(T)[1],3).tolist() for T in [2,3]}
print(info)
# 地図の図
d=pickle.load(open('bowmap.pkl','rb')); FB,VB,res=d['FB'],d['VB'],d['res']
cats={344:0,1227:1,1954:2}; img=np.full((len(FB),len(VB)),np.nan); mixed=np.zeros_like(img,bool)
for a in range(len(FB)):
    for b in range(len(VB)):
        r=res[a,b]; snd=r[:,2]>1e-6; ms=[round(d['f'][int(i)]) for i in r[:,0]]
        if not snd.any(): continue
        clean=snd.all() and len(set(ms))==1 and (r[:,1]>0.8).all()
        m=max(set([x for x,s_ in zip(ms,snd) if s_]),key=ms.count)
        img[a,b]=cats.get(m,3); mixed[a,b]=not clean
plt.rcParams['font.family']=['Noto Sans CJK JP', 'Yu Gothic', 'Meiryo', 'MS Gothic']
fig,ax=plt.subplots(figsize=(7.2,4.6))
cm=ListedColormap(['#2c6fb7','#c0392b','#d4a017','#888888'])
ax.imshow(img,origin='lower',cmap=cm,vmin=0,vmax=3,aspect='auto')
for a in range(len(FB)):
    for b in range(len(VB)):
        if mixed[a,b]: ax.text(b,a,'×',ha='center',va='center',color='w',fontsize=11,fontweight='bold')
        if np.isnan(img[a,b]): ax.text(b,a,'·',ha='center',va='center',color='#999',fontsize=10)
ax.set_xticks(range(len(VB)),[f'{v:g}' for v in VB]); ax.set_yticks(range(len(FB)),[f'{x:g}' for x in FB])
ax.set_xlabel('弓速 [m/s]'); ax.set_ylabel('弓圧 [N]')
ya=np.interp(np.log(4.0),np.log(FB),np.arange(len(FB))); ax.plot(3.5,ya,'o',ms=14,mfc='none',mec='k',mew=2)
ax.annotate('前回の条件',(3.5,ya),(4.6,ya+2.2),arrowprops=dict(arrowstyle='->'),fontsize=9)
from matplotlib.patches import Patch
ax.legend(handles=[Patch(color='#2c6fb7',label='343Hz'),Patch(color='#c0392b',label='1227Hz'),Patch(color='#d4a017',label='1954Hz'),Patch(color='#888',label='その他'),Patch(color='w',ec='#999',label='· 鳴らない'),Patch(color='#555',label='× 立ち上がりで結果が変わる\n   または複数モードが混在')],
          loc='upper left',bbox_to_anchor=(1.01,1),fontsize=8,frameon=False)
import os; os.makedirs('out',exist_ok=True)
fig.tight_layout(); fig.savefig('out/bow_map.png',dpi=120)
pickle.dump(info,open('bowdemo_info.pkl','wb'))
