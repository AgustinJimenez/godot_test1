"""Fits the curves of a step of the procedural walk lab together: the roll of the foot, its lift and reach in the air, and the hips' rise.

    python tools/walk_gait_fit/fit_step_curves.py STRIDE CADENCE KNEE_WEIGHT SURGE BACK BOB OUT.json
    python tools/walk_gait_fit/fit_step_curves.py .375 .82 1.5 .008 .08 .030 fit.json     (the ones in lab_walk_style_native.cpp; seconds)

ROLL goes to ROLL[]. REST is: hips' height, bob, cos and sin of twice the bob (over the bob in hips_rise), its phase, swing_lift's three figures, swing_reach's two.
docs/procedural_walk_experiment.md, "The shake" and "The legs", says why they are fitted together. Needs numpy and scipy. Judge the result with --natural-check.
"""
import sys,numpy as np
from scipy.optimize import least_squares
from scipy.interpolate import PchipInterpolator

# The body, m, of the default male in the idle (skeleton space): change these for another one.
UP, KNEE, ANKLE, TOE = (np.array(v) for v in ((.1092793, .9251007, -.0050395), (.1463389, .4974668, .0112932), (.1739889, .0619906, -.005998), (.200667868, .02006903, .13735318)))
A=np.linalg.norm(UP-KNEE);B=np.linalg.norm(KNEE-ANKLE);L=A+B;foot=np.linalg.norm(TOE-ANKLE)
BY=-np.sin(np.radians(16.16))*foot;BZ=np.cos(np.radians(16.16))*foot;AY=.09
STR=float(sys.argv[1]);CAD=float(sys.argv[2]);KW=float(sys.argv[3]) if len(sys.argv)>3 else 1.; SURGE=float(sys.argv[4]); BOB=float(sys.argv[6])
SW=.4;TR=2*STR/(1-SW);HB=.055;TL=.075;ST=.007;TOE=42.;K=25;N=240;NZ=-.0223-(float(sys.argv[5]) if len(sys.argv)>5 else 0.);nx=.0577
hip=np.array([.1109,-.0507,-.0177]);c=np.arange(N)/N;ph=2*np.pi*c;FL=.1*np.pi
ss5=lambda x:(lambda x:x**3*(10-15*x+6*x*x))(np.clip(x,0,1))
def bs(co):
    x=c*K;i=np.floor(x).astype(int);t=x-i;g=lambda k:co[(i+k)%K]
    return ((1-t)**3*g(-1)+(3*t**3-6*t*t+4)*g(0)+(-3*t**3+3*t*t+3*t+1)*g(1)+t**3*g(2))/6
free=[i for i in range(K) if not 13<=i<=16];nf=len(free);u=np.clip(c/SW,0,1);s=c<SW;b3=np.where(s,64*(u*(1-u))**3,0)
def model(p,case=(0,0,1,0)):
    o0,o1,share,dh=case;o=np.where(s,o0+(o1-o0)*ss5(u),o1);co=np.zeros(K);co[free]=p[:nf]
    low,bob,h4c,h4s,ph2,l0,l1,l2,x0,x1=p[nf:nf+10];th=bs(co)*share;r=np.radians(-th)
    def roll(py,pz):return py-(py*np.cos(r)-pz*np.sin(r)),pz-(py*np.sin(r)+pz*np.cos(r))
    by,bz=roll(BY,BZ);by=by+ST*np.clip(-th/TOE,0,1);hy,hz=roll(-AY,-HB);m=np.where(s,ss5(u),(th>0)*1.)
    oy=by+(hy-by)*m;oz=bz+(hz-bz)*m
    z=np.where(s,-STR+(2*STR+TR*SW)*ss5(u)-TR*SW*u,STR*(1-2*(c-SW)/(1-SW)))+b3*(x0+x1*(2*u-1))+o
    tip=np.where(s,TL*np.sin(np.radians(np.maximum(0,-th)*.5*ss5(2*u))),0);y=AY+oy+tip+b3*(l0+l1*(2*u-1)+l2*(2*u-1)**2)
    H=dh+low+bob*(.5-.5*np.cos(2*ph+ph2))+h4c*np.cos(4*ph)+h4s*np.sin(4*ph)
    ya=np.radians(np.cos(ph+FL)*5);ro=np.radians(-np.sin(ph+.25*np.pi)*2.5)
    X=hip[0]*np.cos(ro)-hip[1]*np.sin(ro);Y=hip[0]*np.sin(ro)+hip[1]*np.cos(ro);Z=hip[2]
    X,Z=X*np.cos(ya)+Z*np.sin(ya),-X*np.sin(ya)+Z*np.cos(ya);X=X-np.sin(ph+FL)*.022;Z=Z+SURGE*np.sin(2*ph+.69)
    d=np.sqrt((X-nx)**2+(H+Y-y)**2+(Z-(NZ+z+oz))**2);cs=(d*d-A*A-B*B)/(2*A*B)
    f=np.degrees(np.arccos(np.clip(cs,-1,.99995)));f=np.where(d>L*.9999,-400*(d/L-.9999),f)
    return f,th,y,H,y+BY*np.cos(r)-BZ*np.sin(r)
g=np.array([0,5,12,20,30,40,50,60,66,73,80,87,94,100])/100;kg=np.array([8,12,17,15,10,8,13,36,50,60,53,34,14,8.])
ref=PchipInterpolator(np.r_[g[:-1]-1,g,g[1:]+1],np.r_[kg[:-1],kg,kg[1:]])((c-SW)%1)
pk=np.array([(-.1,-15),(-.05,-28),(0,-44),(.05,-50),(.12,-36),(.2,-14),(.3,8),(.36,18),(.4,18),(.47,4),(.51,0),(.66,0),(.75,-3),(.82,-7),(.9,-15),(.95,-28),(1,-44),(1.05,-50)])
pref=PchipInterpolator(pk[:,0],pk[:,1])(c)
fr=4*CAD                       # samples a frame at 60 fps
def acc(f):
    q=np.interp((np.arange(N)+fr)%N,np.arange(N+1),np.r_[f,f[0]]);w=np.interp((np.arange(N)-fr)%N,np.arange(N+1),np.r_[f,f[0]]);return q-2*f+w
CASES=[((0,0,1,0),1.),((.016,.016,1,.002),.6),((-.016,-.016,1,0),.5),((-.016,.016,.88,.002),.6),((.016,-.016,1.12,0),.6)]
def res(p):
    R=[]
    for cs,w in CASES:
        f,th,y,H,ty=model(p,cs);a=acc(f);R+=[w*.25*KW*(f-ref),w*1.3*a,w*.25*a*np.abs(a),w*3*np.maximum(0,5-f)]
    f,th,y,H,ty=model(p);sw=(c>.03)&(c<.37)
    R+=[.25*(th-pref),.8*acc(th),400*np.maximum(0,AY+BY+.012-ty)[sw],np.maximum(0,acc(H*1000)-1.)*2,2*np.maximum(0,th[s&(c<.12)]),3*np.maximum(0,-th[(c>.36)&(c<.52)]),3*np.maximum(0,th[c>.5]),p[nf+5:]*3,[600*(np.ptp(H)-BOB)],3*np.maximum(0,th-20),np.atleast_1d(60*np.minimum(0,H[int(.93*N)]-H.min()-.0)),40*(H[[int(.44*N),int(.94*N)]]-H.min())*10]
    return np.concatenate(R)
co=[pref[int(i/K*N)%N] for i in free];x0=np.r_[co,.965,.035,0,0,.6,.05,.05,.1,.1,0]
lo=np.r_[[-75]*nf,.88,.015,-.01,-.01,-1.5,-.05,-.15,-.15,-.2,-.2];hi=np.r_[[35]*nf,1.0,.06,.01,.01,2,.2,.2,.3,.25,.2]
best=None;rng=np.random.default_rng(3)
for k in range(4):
    q=least_squares(res,np.clip(x0+(k>0)*rng.normal(size=len(x0))*(hi-lo)*.05,lo+1e-6,hi-1e-6),bounds=(lo,hi),max_nfev=100)
    if best is None or q.cost<best.cost:best=q
p=best.x;print('BACK',sys.argv[3:7],'stride',STR,'cadence',CAD,'speed %.2f'%(TR*CAD),'cost',round(best.cost,1))
for cs,_ in CASES:
    f,th,y,H,ty=model(p,cs);a=abs(acc(f));print(cs,'jolt %.2f@%.2f knee %.0f..%.0f land %.0f'%(a.max(),c[a.argmax()],f.min(),f.max(),f[96]))
f,th,y,H,ty=model(p);ix=np.arange(0,N,12);print('at   ',np.round(c[ix],2).tolist());print('knee ',np.round(f[ix]).astype(int).tolist());print('ref  ',np.round(ref[ix]).astype(int).tolist());print('pitch',np.round(th[ix]).astype(int).tolist());print('hips %.3f..%.3f lowest %.2f toe clear %.3f'%(H.min(),H.max(),c[H.argmin()],(ty-AY-BY)[(c>.03)&(c<.37)].min()))
full=np.zeros(K);full[free]=p[:nf];print('ROLL',np.round(full,2).tolist());print('REST',np.round(p[nf:],4).tolist())

import json;json.dump(dict(stride=STR,cad=CAD,back=float(sys.argv[5]),surge=SURGE,roll=full.tolist(),rest=p[nf:].tolist(),cost=best.cost),open(sys.argv[7],'w'))
