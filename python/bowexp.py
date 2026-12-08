import numpy as np, pickle, itertools, json
from bowmap import sim, classify, M, f, keep, NM, SRS, BOW
gv=M['gv'][:,keep]; grid=M['grid']
idx={round(x):i for i,x in enumerate(f)}
TARGETS=[1,2,3,7]   # 343, 484, 670, 1227 Hz
def touch_point(T):
    comp=[j for j in range(NM) if j!=T and f[j]<3000]
    rel=np.abs(gv[:,T])/np.abs(gv[:,T]).max()
    score=(gv[:,comp]**2).min(axis=1)  # 競合モードを「どれも」減衰できる点
    score=np.where(rel<0.03, score, -1)
    score=np.where(np.linalg.norm(grid-BOW,axis=1)>0.04, score, -1)
    i=int(np.argmax(score)); return grid[i], gv[i], rel[i], score[i]
F0,V0=2.6,0.2
PERT=list(itertools.product([0.7,1.0,1.4],[0.7,1.0,1.4],[0.1,0.2,0.3,0.4]))
DUR=3.0
def run(T,method,fbk,vbk,rp):
    n=int(DUR*SRS); t=np.arange(n)/SRS
    kw={}
    if 'seed' in method:
        s=np.zeros(NM); s[T]=0.05; kw['seed']=s
    if 'touch' in method:
        p,ph,_,_=touch_point(T); kw['pht']=ph
        kw['ctouch']=np.interp(t,[0,0.6,0.9,DUR],[40,40,0,0]) if 'release' in method else np.full(n,40.0)
    if 'pi' in method:
        kw.update(target=T,setpoint=0.1,kp=0.5,ki=4.0,fbmin=0.5,fbmax=12.0)
    out,E,fbu=sim(F0*fbk,V0*vbk,rp,DUR,**kw)
    i,frac,tot=classify(E)
    amp=np.sqrt(2*E[-10:,T].mean())
    return dict(ok=bool(tot>1e-6 and i==T and frac>0.8), mode=int(i), amp=float(amp), fb_end=float(fbu[-1]))
if __name__=='__main__':
    for k in TARGETS+[11]: print(k, round(f[k],1), 'bow coupling', round(M['vb'][keep][k]**2,3))
    methods=['none','seed','touch','seed+touch','seed+touch+release','seed+touch+release+pi']
    results={}
    for T in TARGETS:
        p,ph,rel,sc=touch_point(T)
        print(f'target {round(f[T])}Hz touch at {np.round(p,3)} |phi_T| rel {rel:.3f}')
        for m in methods:
            R=[run(T,m,*pp) for pp in PERT]
            okr=np.mean([r['ok'] for r in R]); amps=np.array([r['amp'] for r in R if r['ok']])
            cv=amps.std()/amps.mean() if len(amps)>1 else float('nan')
            results[(T,m)]=dict(ok=okr,cv=cv,amp=amps.mean() if len(amps) else 0)
            print(f'   {m:24s} success {okr*100:5.1f}%  amp mean {results[(T,m)]["amp"]:.3f} spread(CV) {cv:.2f}')
    pickle.dump(results,open('bowexp.pkl','wb'))
