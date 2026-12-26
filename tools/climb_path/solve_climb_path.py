"""Finds the climb over an edge that the joints of a person allow (docs/human_joint_limits.md). Needs torch with CUDA, about 2 minutes.
python solve_climb_path.py [SEED] [START.npz]: starts from climb_path.npz and writes it again; put_climb_path.py then writes the tables into the source."""
import torch,math,sys,os,numpy as np
torch.manual_seed(int(sys.argv[1]) if len(sys.argv)>1 else 0); D='cuda'; B=128
R=math.radians
HERE=os.path.dirname(os.path.abspath(__file__))
ts=np.arange(1.35,3.901,.05); N=len(ts); t=torch.tensor(ts,device=D,dtype=torch.float32)
HIPS=torch.tensor([0,.9758,.0126],device=D); BACK=[torch.tensor(v,device=D) for v in ([0,.0872,.0169],[0,.103,-.0167],[0,.1225,-.0534],[0,.0819,0.])]
SHO=torch.tensor([.1657,0,.0304],device=D); L1,L2=.4295,.4367; A1,A2=.254,.262; NX,NY=.0933,.087
def roll_of(p): # the ankle, as the foot turns over its ball
    a=np.radians(-np.asarray(p)); y,z=-.0422,.1457; return y-(y*np.cos(a)-z*np.sin(a)), z-(y*np.sin(a)+z*np.cos(a))
_d=np.load(sys.argv[2] if len(sys.argv)>2 else os.path.join(HERE,'climb_path.npz')); init=_d['z']; HAND0=[float(a) for a in _d['hand']]; HAND0+=[.13,.72][len(HAND0)-4:]
# columns: hips up, ahead, aside; pelvis lean, back bend (/60); pelvis, chest aside (rad); first foot xyz; second foot xyz; knees out (/60); hands on the edge x x z z; elbows out (/10); foot pitch (/60)
V=init.shape[1]
s=lambda x:np.clip(x,0,1)**2*(3-2*np.clip(x,0,1))
HA,HB,HC=2.08,2.50,2.90; ga,gb,gc=s((ts-HA)/.3),s((ts-HB)/.32),s((ts-HC)/.26) # the first hand onto the top, the second, the first further ahead
ga,gb,gc=[torch.tensor(g,device=D,dtype=torch.float32) for g in (ga,gb,gc)]
i0=torch.tensor(init,device=D,dtype=torch.float32)
n=torch.randn(B,8,V,device=D); n=torch.nn.functional.interpolate(n.transpose(1,2),size=N,mode='linear',align_corners=True).transpose(1,2)
amp=torch.tensor([.08,.08,.05,.3,.15,.1,.2,.08,.05,.05,.08,.1,.1,.3,.4,0,0,0,0,.2,.2,0,.2],device=D)
fade=torch.tensor(s((ts-1.35)/.3)*s((3.9-ts)/.3),device=D,dtype=torch.float32)[None,:,None]
x=(i0[None]+n*amp*fade*torch.linspace(0,1.5,B,device=D)[:,None,None]).clone().requires_grad_(True)
hand=(torch.tensor(HAND0,device=D)+torch.randn(B,6,device=D)*torch.tensor([.03,.03,.05,.08,.04,.06],device=D)).requires_grad_(True) # on the top: x x z z, and the first one's second place x z
free=torch.ones(N,V,device=D); free[:2]=0; free[-2:]=0; free[-2:,[7,10]]=1
free[:,15:19]=0; free[:,21]=0
free[ts<2.34,10:13]=0; free[ts<2.34,14]=0; free[ts<2.34,22]=0
def rx(a,v): c,q=torch.cos(a),torch.sin(a); return torch.stack([v[...,0],v[...,1]*c-v[...,2]*q,v[...,1]*q+v[...,2]*c],-1)
def rz(a,v): c,q=torch.cos(a),torch.sin(a); return torch.stack([v[...,0]*c-v[...,1]*q,v[...,0]*q+v[...,1]*c,v[...,2]],-1)
bent=lambda P,Q,v:rz(Q,rx(P,v)); unb=lambda P,Q,v:rx(-P,rz(-Q,v))
nrm=lambda v:torch.sqrt((v*v).sum(-1)+1e-9)
def two(a,b,l1,l2,pole):
    w=b-a; d=nrm(w); u=w/d[...,None]; dd=torch.clamp(d,.12,(l1+l2)*.998); c=(l1*l1+dd*dd-l2*l2)/(2*dd); h=torch.sqrt(torch.clamp(l1*l1-c*c,1e-7)); p=pole-u*(pole*u).sum(-1,keepdim=True); p=p/nrm(p)[...,None]
    return a+u*c[...,None]+p*h[...,None],d
def pts(a,b,k): f=torch.linspace(0,1,k,device=D); return a[...,None,:]+(b-a)[...,None,:]*f[:,None]
def sd(p): # to the platform
    q0,q1=p[...,1],-p[...,2]; return torch.sqrt(torch.relu(q0)**2+torch.relu(q1)**2+1e-9)+torch.minimum(torch.maximum(q0,q1),torch.zeros_like(q0))
def seg(a0,b0,a1,b1): return torch.cdist(pts(a0,b0,9),pts(a1,b1,9)).flatten(-2).min(-1).values
deg=57.2958; hinge=lambda v:torch.relu(v)**2
def pose(z,hand):
    y,zz,over,P,S,pr,cr=[z[...,i] for i in range(7)]; P=P*R(60); S=S*R(60); Z=torch.zeros_like(y)
    hip0=torch.stack([over,HIPS[1]+y,HIPS[2]+zz],-1); hold={}
    E=lambda v:v.expand(*y.shape,3)
    at=hip0; js=[hip0]
    for sh,b in zip((0,.3,.65,1.),BACK): at=at+bent(P+S*sh,pr+(cr-pr)*sh,E(b)); js.append(at)
    r=dict(back=js,P=P,S=S,pr=pr,cr=cr,y=y)
    for i,out in ((0,1.),(1,-1.)):
        o=torch.tensor([out,1,1],device=D); sh=at+bent(P+S,cr,E(SHO*o))
        g=(ga,gb)[i]; hx=z[...,15+i]*(1-g)+hand[:,None,i]*g; hz=-.045*(1-g)+hand[:,None,2+i]*g; m=gc if i==0 else gc*0; hx=hx*(1-m)+hand[:,None,4]*m; hz=hz*(1-m)+hand[:,None,5]*m; h=torch.stack([hx,.034+.06*torch.sin(math.pi*g)+.06*torch.sin(math.pi*m)+Z,hz],-1)
        fl=.55+.15*z[...,19+i]*10*torch.clamp((sh[...,1]-h[...,1])/.3,0,1)
        el,d=two(sh,h,A1,A2,torch.stack([out*fl,Z-.83,Z-.09],-1)); r[f'arm{i}']=(sh,el,h,d)
        j=hip0+bent(P,pr,E(torch.tensor([out*.1098,-.0496,-.0177],device=D))); an=z[...,7+3*i:10+3*i]
        yaw=(R(6)+(R(40)*(an[...,0]-NX) if i==0 else 0))*.5; k=torch.tan(torch.clamp(z[...,13+i],-1,1)*R(60))
        f=torch.stack([out*(k+torch.sin(yaw+Z)),Z,torch.cos(yaw+Z)],-1); w=an-j; pole=torch.stack([-f[...,0]*w[...,1],w[...,0]*f[...,0]+w[...,2]*f[...,2],-f[...,2]*w[...,1]],-1)
        kn,dl=two(j,an,L1,L2,pole); th=unb(P,pr,(kn-j)/L1); s_=unb(P,pr,(an-kn)/L2)
        fx=torch.atan2(th[...,2],-th[...,1]); fx=torch.where(fx<-1.57,fx+2*math.pi,fx); ab=torch.asin(torch.clamp(th[...,0]*out,-.999,.999)); q=rz(-ab*out,rx(fx,s_))
        fold=torch.acos(torch.clamp((th*s_).sum(-1),-.999,.999)); tw=torch.atan2(-q[...,0]*out,-q[...,2]+1e-6)*torch.clamp((fold*deg-15)/15,0,1)
        r[f'leg{i}']=(j,kn,an,dl,fx*deg,ab*deg,tw*deg,fold*deg,th)
    return r
tt=t[None]; LEADDOWN=(tt>=2.0).float(); TRAILDOWN=(tt>=3.3).float(); HOLDS=(tt<=3.52).float()
def foot_sd(an,p):
    a=-p*R(60); o=torch.tensor([[0,-.085,-.05],[0,-.08,.14],[0,-.075,.25]],device=D); v=rx(a[...,None],o.expand(*p.shape,3,3)); return sd(an[...,None,:]+v)
def cost(z,hand,full=False):
    r=pose(z,hand); c={}
    c['spine']=hinge(r['S']*deg-62)/60+hinge(-r['S']*deg)/100+hinge((r['cr']-r['pr']).abs()*deg-16)/50+hinge(r['pr'].abs()*deg-9)/50
    HELD=(tt<=3.36).float(); LEAVES=((3.7-tt)/.2).clamp(0,1) # (a hand lets go from 3.36 on, and still lies there for a while)
    c['reach']=sum(((r[f'arm{i}'][3]-.503).relu()**2)*4e4*HELD for i in (0,1))
    FLAT=torch.tensor([0,.156,.988],device=D)
    c['wrist']=sum(LEAVES*(hinge(torch.acos((((r[f'arm{i}'][2]-r[f'arm{i}'][1])/A2)*FLAT).sum(-1).clamp(-.999,.999))*deg-86)/12) for i in (0,1))
    c['legreach']=sum(((r[f'leg{i}'][3]-.845).relu()**2)*4e4 for i in (0,1))
    j=0
    for i in (0,1):
        _,_,_,_,fx,ab,tw,fo,_=r[f'leg{i}']; j=j+hinge(fx-117)/20+hinge(fx-123)/2+hinge(fx-(78+.7*fo))/30+hinge(-fx-15)/30+hinge(ab-35)/30+hinge(ab-43)/3+hinge(-ab-8)/30+hinge(tw.abs()-36)/60+hinge(fo-140)/30
    c['joint']=j
    k=0
    for i in (0,1):
        sh,el,h,_=r[f'arm{i}']; on=HOLDS
        for l in (0,1):
            jn,kn,an=r[f'leg{l}'][:3]; mid=sh+(el-sh)*.25
            tip=h+torch.tensor([0,.01,.14],device=D)
            for a,b,ra in ((mid,el,.055),(el,h,.05),(h,tip,.045)):
                k=k+on*((ra+.135+(.02*torch.sin(math.pi*gb) if i==1 and l==1 else 0)-seg(a,b,jn,kn)).relu()**2+(ra+.110-seg(a,b,kn,an)).relu()**2)
        for e in (-.075,0.,.075):
            q=[r['back'][m]+bent(r['P']+r['S']*u,r['pr']+(r['cr']-r['pr'])*u,torch.tensor([e,0.,.02],device=D).expand(*r['y'].shape,3)) for m,u in ((0,0.),(2,.65),(4,1.))]
            for a,b in ((q[0],q[1]),(q[1],q[2])): k=k+on*((.200-seg(sh+(el-sh)*.55,el,a,b)).relu()**2+(.178-seg(el,h,a,b)).relu()**2)
    k=k+(.135-seg(*r['leg0'][:2],*r['leg1'][:2])).relu()**2*0+(.12-seg(r['leg0'][1],r['leg0'][2],r['leg1'][1],r['leg1'][2])).relu()**2
    c['stance']=hinge(z[:,-12:,7]-z[:,-12:,10]-.40).mean(1)[:,None]*900
    c['clip']=k*20000
    w=0
    for i in (0,1):
        jn,kn,an=r[f'leg{i}'][:3]; f=torch.linspace(0,1,8,device=D)
        w=w+((.110-.028*f-sd(pts(jn,kn,8))).relu()**2).sum(-1)+((.074-.018*f-sd(pts(kn,an,8)))[...,:7].relu()**2).sum(-1)
        w=w+((.05-foot_sd(an,z[...,21+i])).relu()**2).sum(-1)*(1-(LEADDOWN if i==0 else TRAILDOWN))
    w=w+(.125-sd(r['back'][0])).relu()**2+(.12-sd(r['back'][1])).relu()**2+(.12-sd(r['back'][2])).relu()**2
    c['wall']=w*8000
    c['plant']=(LEADDOWN*((z[...,8]-NY)**2))*4e4+TRAILDOWN*((z[...,11]-NY)**2)*4e4
    m=0
    for a,on in ((z[...,[7,9]],LEADDOWN),(z[...,[10,12]],TRAILDOWN)): m=m+(((a[:,1:]-a[:,:-1])**2).sum(-1)*on[:,:-1]).sum(1)*4e5/N
    c['slide']=m[:,None]
    acc=z[:,2:]-2*z[:,1:-1]+z[:,:-2]; W=torch.tensor([30,30,30,12,12,12,12,10,8,8,10,6,6,3,3,0,0,0,0,2,2,0,1.],device=D)
    c['smooth']=(acc**2*W).sum(-1).sum(1)[:,None]*8
    c['stay']=((z-i0)**2).mean(-1)*.4+((hand-torch.tensor(HAND0,device=D))**2).sum(-1)[:,None]*.3+hinge(.055-hand[:,0:1])*400+hinge(hand[:,0:1]-.10)*4000+hinge(hand[:,4:5]-.16)*400+hinge(.03-hand[:,4:5])*400+hinge(z[:,:,7]-.46).mean(1)[:,None]*900+hinge(hand[:,1:2]+.055)*400
    # his weight goes over the first foot before the second leaves the wall for good
    if full: return c,r
    return sum(v.mean(1) if v.shape[1]>1 else v[:,0] for v in c.values())
if __name__=='__main__':
    opt=torch.optim.Adam([{'params':[x],'lr':.012},{'params':[hand],'lr':.004}]); IT=1000
    for it in range(IT):
        for g,l in zip(opt.param_groups,(.012,.004)): g['lr']=l*(.5*(1+math.cos(math.pi*it/IT))+.02)
        z=x*free+i0*(1-free); l=cost(z,hand); opt.zero_grad(); l.sum().backward(); torch.nn.utils.clip_grad_norm_([x],1e4); opt.step()
        if it%250==0: print(it,float(l.min()),float(l.median()),flush=True)
    with torch.no_grad():
        z=x*free+i0*(1-free); l=cost(z,hand); b=int(l.argmin()); z=z[b:b+1]; h=hand[b:b+1]; c,r=cost(z,h,True)
        print('best',float(l[b]),{k:round(float(v.mean()),3) for k,v in c.items()},'hands',[round(float(a),3) for a in h[0]])
        for i in range(9,N-4,2):
            q=z[0,i]; print('%.2f y %.2f z %.2f ov %.2f P %.0f S %.0f pr %.0f cr %.0f'%(ts[i],q[0],q[1],q[2],q[3]*60,q[4]*60,q[5]*57,q[6]*57),*[' leg%d f%.0f o%.0f t%.0f k%.0f at %.2f %.2f %.2f'%(s_,*[float(r[f'leg{s_}'][m][0,i]) for m in (4,5,6,7)],*q[7+3*s_:10+3*s_].tolist()) for s_ in (0,1)],' wrists %.0f %.0f'%tuple(float(torch.acos((((r[f'arm{m}'][2]-r[f'arm{m}'][1])[0,i]/A2)*torch.tensor([0,.156,.988],device=D)).sum().clamp(-.999,.999))*deg) for m in (0,1)),' clip %.2f wall %.2f'%(c['clip'][0,i],c['wall'][0,i]))
        np.savez(os.path.join(HERE,'climb_path.npz'),ts=ts,z=z[0].cpu().numpy(),hand=h[0].cpu().numpy())
