import numpy as np, pickle, json
import synth as S
from sustain import run_bow, run_feedback
sr=44100
d=pickle.load(open('sustain_modes.pkl','rb'))
def modal(key):
    D=d[key]; f=D['raw']*(S.BASE_F/d['flat']['raw'][0]); return f,S.decay_rate(f),D['vb'],D['vp']
def ramp(n,pts):  # pts: [(t,val),...]
    t=np.arange(n)/sr; return np.interp(t,[p[0] for p in pts],[p[1] for p in pts])
def peaks(y,t0,t1):
    seg=y[int(t0*sr):int(t1*sr)]; sp=np.abs(np.fft.rfft(seg*np.hanning(len(seg)))); fr=np.fft.rfftfreq(len(seg),1/sr)
    return float(fr[np.argmax(sp)])
info={}
# 弓: 一定の弓圧
for key,P in [('flat',4.0),('dome',3.0)]:
    f,sig,pb,pp=modal(key); n=int(8.0*sr)
    vb=ramp(n,[(0,0),(0.3,0.25),(6.5,0.25),(6.6,0)])
    y=run_bow(f,sig,pb,pp,np.where(np.arange(n)<6.6*sr,P,0.0),vb)
    S.save(f'bow_{key}',y); info[f'bow_{key}']=peaks(y,4,6); info[f'bow_{key}_force']=P
# 弓: 弓圧を変えて弾く (平板)。各ストロークは静止状態から3秒、音量は個別に正規化
f,sig,pb,pp=modal('flat'); press=[4.0,5.0]; parts=[]; info['bow_pressure_peak']=[]
for P in press:
    n=int(4.2*sr); vb=ramp(n,[(0,0),(0.2,0.25),(3.0,0.25),(3.1,0)])
    y=run_bow(f,sig,pb,pp,np.where(np.arange(n)<3.1*sr,P,0.0),vb)
    info['bow_pressure_peak'].append(round(peaks(y,2.0,3.0)))
    parts+= [y/np.abs(y).max(), np.zeros(int(0.3*sr))]
S.save('bow_pressure_sweep',np.concatenate(parts)); info['bow_pressure']=press
# フィードバック: ドームのモードを選んで旋律にする
f,sig,pb,pp=modal('dome')
seq=[0,1,2,6,10,6,2,1,0]; dur=1.3; n=int((len(seq)*dur+2.5)*sr)
fc=np.repeat([f[i] for i in seq],int(dur*sr)); fc=np.r_[fc,np.full(n-len(fc),fc[-1])]
G=ramp(n,[(0,0.05),(len(seq)*dur,0.05),(len(seq)*dur+0.05,0)])
y=run_feedback(f,sig,pb,pp,G,fc,Q=30); S.save('feedback_dome_melody',y)
info['feedback_targets']=[round(f[i],1) for i in seq]
info['feedback_heard']=[round(peaks(y,k*dur+0.4,k*dur+0.95)) for k in range(len(seq))]
print(json.dumps(info,indent=1)); json.dump(info,open('out/sustain_info.json','w'),indent=1)
