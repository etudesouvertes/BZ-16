import numpy as np, itertools, pickle
from bowmap import sim, classify, M, f, keep, NM, SRS, BOW
from bowexp import touch_point, PERT
gv=M['gv'][:,keep]; grid=M['grid']
DUR=3.0
def evaluate(T,F0,V0,seed=True,touch=False,pi=None,phb=None,pert=PERT):
    R=[]
    for fbk,vbk,rp in pert:
        n=int(DUR*SRS); kw={}
        if seed: s=np.zeros(NM); s[T]=0.05; kw['seed']=s
        if touch: _,ph,_,_=touch_point(T); kw['pht']=ph; kw['ctouch']=np.full(n,40.0)
        if pi=='vb': kw.update(target=T,setpoint=0.1,kp=0.5,ki=4.0,fbmin=0.5,fbmax=2.0,ctrl_vb=True)
        if pi=='fb': kw.update(target=T,setpoint=0.1,kp=0.5,ki=4.0,fbmin=0.5,fbmax=12.0)
        out,E,_=sim(F0*fbk,V0*vbk,rp,DUR,phb_override=phb,**kw)
        i,frac,tot=classify(E); R.append((tot>1e-6 and i==T and frac>0.8, np.sqrt(2*E[-10:,T].mean()), int(i)))
    ok=np.mean([r[0] for r in R]); a=np.array([r[1] for r in R if r[0]])
    lost=np.unique([round(f[r[2]]) for r in R if not r[0]]).tolist()
    return ok, (a.std()/a.mean() if len(a)>1 else np.nan), lost
print('--- 動作点 2.6/0.2 で音量制御の比較 (種まきあり)')
for T in [1,7]:
    for pi in [None,'fb','vb']:
        ok,cv,lost=evaluate(T,2.6,0.2,pi=pi); print(f' {round(f[T])}Hz PI={pi}: success {ok*100:.0f}%  CV {cv:.2f}  外れたときのモード {lost}')
print('--- 地図から選んだ動作点 (種まきあり / なし)')
for T,F0,V0 in [(1,1.1,0.15),(7,4.0,0.17),(11,1.8,0.1)]:
    for seed in [False,True]:
        ok,cv,lost=evaluate(T,F0,V0,seed=seed); print(f' {round(f[T])}Hz Fb={F0} vb={V0} seed={seed}: success {ok*100:.0f}% CV {cv:.2f} 外れ {lost}')
    ok,cv,lost=evaluate(T,F0,V0,seed=True,pi='vb'); print(f' {round(f[T])}Hz Fb={F0} vb={V0} seed+PI(vb): success {ok*100:.0f}% CV {cv:.2f} 外れ {lost}')
print('--- 弓の位置をモードごとに選ぶ (484Hz, 670Hz)')
from matplotlib.path import Path
import curved as C
for T in [2,3]:
    others=[j for j in range(NM) if j!=T and f[j]<3000]
    edge=np.array([Path(C.outline).contains_point(p,radius=-0.03) for p in grid])  # 縁から3cm以内を除外しない: 縁寄りを許す
    score=gv[:,T]**2/ (gv[:,others]**2).mean(1)
    i=int(np.argmax(score)); pb=gv[i]
    print(f' {round(f[T])}Hz 弓位置 {np.round(grid[i],3)} 結合 {pb[T]**2:.2f} (元の位置 {M["vb"][keep][T]**2:.2f})')
    for F0,V0 in [(1.5,0.15),(2.6,0.2),(4,0.2)]:
        for touch in [False,True]:
            ok,cv,lost=evaluate(T,F0,V0,seed=True,touch=touch,phb=pb); print(f'    Fb={F0} vb={V0} seed touch={touch}: success {ok*100:.0f}% CV {cv:.2f} 外れ {lost}')
