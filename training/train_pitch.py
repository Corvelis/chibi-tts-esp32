import sys
import numpy as np,torch,torch.nn as nn,torch.nn.functional as F
from pathlib import Path
import time,shutil
torch.set_num_threads(3);torch.manual_seed(78)
def load(name):
 p=Path(name+'.dat')
 assert p.is_file()
 x=torch.from_numpy(np.fromfile(p,'<f4').reshape(-1,222))
 assert x.isfinite().all()
 return x
def ctx(x,k):
 return F.pad(x,(0,0,k,k)).unfold(0,2*k+1,1).transpose(1,2).flatten(1)
class Model(nn.Module):
 def __init__(self):
  super().__init__()
  self.layers=nn.ModuleList([nn.Linear(a,b) for a,b in [(192,48),(320,64),(192,64),(192,16)]])
 def forward(self,d):
  a,b,c,e=self.layers
  mask=(d[:,204:205]+d[:,205:206]+d[:,206:207]>0).float()
  h=torch.cat((a(d[:,:192]),d[:,192:208]),-1)*mask
  h=F.gelu(b(ctx(h,2)))*mask
  h=F.gelu(c(ctx(h,1)))*mask
  return e(ctx(h,1))[:,:7]
 @torch.no_grad()
 def export(self):
  blob=bytearray()
  for i,l in enumerate(self.layers):
   w,b=l.weight,l.bias
   if not i:b=b-w@center
   scale=w.abs().amax(1).clamp_min(1e-9)/127
   blob.extend((w/scale[:,None]).round().to(torch.int8).numpy().tobytes())
   blob.extend(b.numpy().tobytes());blob.extend(scale.numpy().tobytes())
  Path('pitch.bin').write_bytes(blob)
def metric(err,v):
 w=v[:,215:]
 return ((err.abs()*w).sum()/w.sum()).item()
def normalize(v):
 v[:,:192]-=center
 return v
def train():
 global center
 tr=torch.cat([load(p.stem) for p in sorted(Path('.').glob('shard??.dat'))])
 center=tr[tr[:,206]>0,:192].mean(0)
 tr=normalize(tr)
 v=normalize(load('valid.txt'))
 gt=normalize(load('greeting.train'))
 gv=normalize(load('greeting.val'))
 t0=time.monotonic()
 print('train',len(tr),len(gt),'before',metric(v[:,208:215],v),metric(gv[:,208:215],gv))
 model=Model()
 opt=torch.optim.AdamW(model.parameters(),lr=.002,weight_decay=.008)
 n=3 if "--smoke" in sys.argv else 7800
 sched=torch.optim.lr_scheduler.OneCycleLR(opt,.002,n,pct_start=.065,div_factor=6)
 def batch(d,b):
  idx=torch.randint(len(d)-40,(b,1))+torch.arange(40)
  x=d[idx].clone();x[:,:4,215:]=0;x[:,-4:,215:]=0
  return x.flatten(0,1)
 best=1e9
 for i in range(1,n+1):
  d=torch.cat([batch(tr,24),batch(gt,5)])
  d[:,:192]+=torch.randn_like(d[:,:192])*.007
  opt.zero_grad(set_to_none=True)
  err=model(d)-d[:,208:215];w=d[:,215:]
  loss=((err.abs()+.36*err.square())*w).mean()
  loss+=.22*((err[:,1:]-err[:,:-1]).abs()*w[:,1:]).mean()
  loss.backward()
  torch.nn.utils.clip_grad_norm_(model.parameters(),2,error_if_nonfinite=True)
  opt.step();sched.step()
  if i==n or i%300==0 or i==1:
   with torch.no_grad():
    ma=metric(model(v)-v[:,208:215],v);mb=metric(model(gv)-gv[:,208:215],gv)
    score=ma+.23*mb
    print(i,round(time.monotonic()-t0,2),round(ma,4),round(mb,4))
    if score<best:
     best=score;model.export();Path('pitch-step.txt').write_text(str(i))
if __name__=='__main__':train()
