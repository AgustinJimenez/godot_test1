"""climb_path.npz -> the climb's tables in lab_move_modifier_native.cpp, with as few keys as keep to the curve. Keys before 1.35 s and after 3.9 s stay as they are in the source."""
import os,re
from bisect import insort
import numpy as np
HERE=os.path.dirname(os.path.abspath(__file__))
M=os.path.join(HERE,'../../native/planet_crust/src/lab_move_modifier_native.cpp')
SRC=open(M,encoding='utf8').read()
NX,NY=.0933,.087
def keys(n):
    m=re.search(r'constexpr MoveKey '+n+r'\[\] = \{(.*)\};',SRC); return [(float(a),float(b)) for a,b in re.findall(r'\{ ([\d.]+), (-?[\d.]+) \}',m[1])]
def roll_of(p): # the ankle, as the foot turns over its ball
    a=np.radians(-np.asarray(p)); y,z=-.0422,.1457; return y-(y*np.cos(a)-z*np.sin(a)), z-(y*np.sin(a)+z*np.cos(a))
d=np.load(os.path.join(HERE,'climb_path.npz')); t=d['ts']; z=d['z'][0] if d['z'].ndim==3 else d['z']; h=d['hand']
G=57.2958; fp,sp=z[:,21]*60,z[:,22]*60; fr,sr=roll_of(fp),roll_of(sp)
o=dict(BODY_UP=z[:,0],BODY_IN=z[:,1],OVER=z[:,2],PELVIS_LEANS=z[:,3]*60,CHEST_LEANS=(z[:,3]+z[:,4])*60,CLIMB_ROLL=-z[:,5]*G,CHEST_ROLLS=-z[:,6]*G,
 FIRST_OUT=z[:,7]-NX,FIRST_UP=z[:,8]-NY-fr[0],FIRST_IN=z[:,9]-fr[1],SECOND_OUT=-z[:,10]-NX,SECOND_UP=z[:,11]-NY-sr[0],SECOND_IN=z[:,12]-sr[1],
 KNEES_OUT=z[:,13]*60,LOOSE_KNEES_OUT=z[:,14]*60,FIRST_ELBOW=z[:,19]*10,SECOND_ELBOW=z[:,20]*10,FIRST_PITCH=fp,SECOND_PITCH=sp)
END=dict(OVER='OVER_FOOT',CHEST_ROLLS=0,CLIMB_ROLL=0)
def simplify(t,v,tol): # as few keys as keep to the curve
    keep=[0,len(t)-1]
    def curve(k):
        x=t[k];y=v[k];m=np.zeros(len(k))
        for i in range(1,len(k)-1):
            a=(y[i]-y[i-1])/(x[i]-x[i-1]);b=(y[i+1]-y[i])/(x[i+1]-x[i]); m[i]=0 if a*b<=0 else 2*a*b/(a+b)
        r=np.zeros(len(t))
        for n,q in enumerate(t):
            i=min(max(np.searchsorted(x,q,'right')-1,0),len(k)-2);L=x[i+1]-x[i];u=(q-x[i])/L
            r[n]=y[i]*(2*u**3-3*u*u+1)+y[i+1]*(3*u*u-2*u**3)+m[i]*L*(u**3-2*u*u+u)+m[i+1]*L*(u**3-u*u)
        return r
    while len(keep)<len(t):
        e=np.abs(curve(np.array(keep))-v); n=int(e.argmax())
        if e[n]<tol: break
        insort(keep,n)
        if keep.count(n)>1: keep.remove(n); break
    return keep
s=open(M,encoding='utf8',newline='').read()
for n,v in o.items():
    deg=abs(v).max()>1.5 or n in('CLIMB_ROLL','CHEST_ROLLS','KNEES_OUT'); k=simplify(t,np.asarray(v),.5 if deg else .003)
    b=keys(n)
    if n in('FIRST_OUT','SECOND_OUT','SECOND_UP','SECOND_IN','FIRST_UP','FIRST_IN','FIRST_PITCH','SECOND_PITCH'): tail=[]
    elif n in END: tail=[(4.4,END[n])]
    else: tail=[q for q in b if q[0]>3.95]
    if n in ('OVER','CHEST_ROLLS'): head=[]
    elif n in('FIRST_ELBOW','SECOND_ELBOW'): head=[(1.0,6.)]
    else: head=[q for q in b if q[0]<1.3]
    ks=head+[(round(float(t[i]),2),float(v[i])) for i in k]+tail
    txt=', '.join('{ %s, %s }'%(float(a),x if isinstance(x,str) else round(float(x),1 if deg else 3)) for a,x in ks)
    m=re.search(r'constexpr MoveKey '+n+r'\[\] = \{.*\};',s); s=s[:m.start()]+f'constexpr MoveKey {n}[] = {{ {txt} }};'+s[m.end():]; print(n,len(ks),end=' ')
s=re.sub(r'HAND_IN\[2\] = \{.*?\}, HAND_WIDE\[2\] = \{.*?\}','HAND_IN[2] = { %.3f, %.3f }, HAND_WIDE[2] = { %.3f, %.3f }'%(h[3],h[2],-h[1],h[0]),s)
s=re.sub(r'NEXT_IN = [\d.]+, NEXT_WIDE = [\d.]+','NEXT_IN = %.3f, NEXT_WIDE = %.3f'%(h[5],h[4]),s)
open(M,'w',encoding='utf8',newline='').write(s)
