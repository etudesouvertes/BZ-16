import numpy as np, time
from plate import normalize_area, modes, E, RHO
from shell import shell_modes, BezierHeight
th=np.linspace(0,2*np.pi,400,endpoint=False)
poly=normalize_area(np.c_[np.cos(th),np.sin(th)])
flat=BezierHeight(np.zeros((4,4)),((-.2,-.2),(.2,.2)))
t=time.time(); r=shell_modes(poly,flat,20); print('flat shell: rigid',np.round(r['rigid_f'],2),'dof',r['n_dof'],round(time.time()-t,2),'s')
p=modes(poly,20,0.06/5000)
print(' shell f',np.round(r['freqs'][:10],1)); print(' plate f',np.round(p['freqs'][:10],1))
class Sphere:
    def __init__(s,R): s.R=R
    def grad(s,x,y): return np.stack([-x/s.R,-y/s.R])
for R in [2.0,1.0,0.5]:
    r=shell_modes(poly,Sphere(R),20)
    w=r['freqs']; 
    print(f'R={R} rise={0.138**2/(2*R)*1000:.1f}mm rigid',np.round(r['rigid_f'],2))
    print('  shell     ',np.round(w[:10],1))
    pred=np.sqrt(p['freqs']**2+E/(RHO*R**2)/(2*np.pi)**2)
    print('  Soedel式  ',np.round(pred[:10],1))
