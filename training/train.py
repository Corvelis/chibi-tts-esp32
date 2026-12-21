import sys
from pathlib import Path
import time,shutil,struct
import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F
from features import pack
torch.set_num_threads(4)
torch.manual_seed(378)
root=Path('.')
def guard():
 if shutil.disk_usage('.').free<10<<30:raise RuntimeError('space guard')
def read(path):
 buf=path.read_bytes()
 k=0; n=0; groups=[]; targets=[]; enc=[]; refs=[]
 while k<len(buf):
  N,=struct.unpack_from('i',buf,k);k+=4
  left=0; seq=[]
  for i in range(N):
   id,ln=struct.unpack_from('ii',buf,k);k+=8
   enc.append(np.frombuffer(buf,'<f2',192,k));k+=384
   m=min(ln,4 if id<8 else 7)
   if m:
    seq.append((i,id,ln,m))
    targets.append(np.frombuffer(buf,'<f2',m*135,k).reshape(m,135))
    k+=270*m
  for j,(i,id,ln,m) in enumerate(seq):
   right=seq[j+1][0] if j+1<len(seq) else N-1
   for h in range(m):
    t=0 if m==1 else (h*(ln-1)+(m-1)//2)//(m-1)
    groups.append((ln,t,id))
    refs.append((n+i,n+left,n+right))
   left=i
  n+=N
 assert k==len(buf)
 enc=torch.from_numpy(np.stack(enc)).float()
 target=torch.from_numpy(np.concatenate(targets)).float()
 index=torch.tensor(refs)
 data=torch.cat((torch.tensor(groups),target[:,:1],enc[index.flatten()].reshape(-1,576),target[:,1:]),1)
 result=pack(data)
 assert torch.isfinite(result).all()
 return result
wt=torch.ones(135)
wt[0]=28
wt[1:81]=20/(torch.arange(80)+4)
wt[81:97]=20/(torch.arange(16)+5)
wt[99:131]=12/(torch.arange(32)+4)
wt[1]=16
wt[99]=9
wt[97:99]=6
wt[131:]=4

class Student(nn.Module):
    def __init__(self,name):
        super().__init__()
        self.widths=(128,64,64)
        self.proj=nn.Linear(192,sum(self.widths))
        sizes=[272,288,288,256,135]
        self.layers=nn.ModuleList(nn.Linear(a,b) for a,b in zip(sizes,sizes[1:]))
    def forward(self,b):
        h=[F.linear(b[:,192*i:192*(i+1)],w,a) for i,(w,a) in enumerate(zip(
            self.proj.weight.split(self.widths),self.proj.bias.split(self.widths)))]
        x=torch.cat([*h,b[:,576:592]],1)
        for layer in self.layers[:-1]:
            x=F.gelu(layer(x))
        return self.layers[-1](x)
    @torch.no_grad()
    def export(self,name):
        out=bytearray()
        for layer in [self.proj,*self.layers]:
            w,b=layer.weight,layer.bias
            if layer is self.proj: b=b-w@xm
            if layer is self.layers[-1]: w,b=w*ys[:,None],b*ys+ym
            scale=w.abs().amax(1).clamp_min(1e-10)/127
            out.extend((w/scale[:,None]).round().to(torch.int8).numpy().tobytes())
            out.extend(b.numpy().tobytes())
            out.extend(scale.numpy().tobytes())
            out.extend(bytes(-len(out)%16))
        assert len(out)==328512
        (root/f'{name}.tmp').write_bytes(out)
        (root/f'{name}.tmp').replace(root/f'{name}.bin')

def run():
 global xm,ym,ys
 guard()
 valid=read(Path('val.bin'))
 assert not set(open('valid.txt')) & set(open('train.txt'))
 files=sorted(Path('.').glob('shard??'))
 assert files
 print('validation',len(valid),'shards',len(files))
 chunks=[]
 for f in files:
  p=f.with_suffix('.bin')
  assert p.is_file()
  a=read(p)
  chunks.append(a.half())
  print(p,len(a))
  del a
 guard()
 train=torch.cat(chunks)
 del chunks
 # Standardization statistics computed only from training records.
 xm=train[:,:192].mean(0,dtype=torch.float32)
 y=train[:,592:].float()
 ym=y.mean(0)
 ys=y.std(0).clamp_min(1e-6)
 del y
 for d in (train,valid):
  for b in d.split(8192):
   for j in range(3):b[:,192*j:192*(j+1)]-=xm
   b[:,592:].sub_(ym).div_(ys)
   assert torch.isfinite(b).all()
 n=len(train)
 print('train',n)
 model=Student('base')
 print('params',sum(p.numel() for p in model.parameters()))
 opt=torch.optim.AdamW(model.parameters(),lr=.002,weight_decay=.006)
 steps=3 if "--smoke" in sys.argv else 20000
 sched=torch.optim.lr_scheduler.OneCycleLR(opt,.002,total_steps=steps,pct_start=.06,div_factor=4)
 start=time.monotonic();best=1e8
 for step in range(1,steps+1):
  b=train.index_select(0,torch.randint(n,(1024,))).float()
  err=model(b)-b[:,592:]
  loss=(wt*(err.square()+.12*err.abs())).mean()
  opt.zero_grad(set_to_none=True)
  loss.backward()
  opt.step();sched.step()
  if step==steps or step%500==0 or step in (1,50,150):
   guard()
   with torch.no_grad():
    err=torch.cat([model(v)-v[:,592:] for v in valid.split(2048)])
    score=float((wt*(err.square()+.12*err.abs())).mean())
    a=(err.abs()*ys).mean(0)
    print('base',step,round(time.monotonic()-start,2),round(score,6),'validation cents / gains / cep',round(a[0].item()*1731,1),round(a[1].item(),3),round(a[99].item(),3),round(a[2:20].mean().item(),3))
    if score<best:
     model.export('base')
     best=score
     Path('decoder-step.txt').write_text(str(step))
     if step in [5000,10000,15000,20000]:shutil.copyfile('base.bin','base%d.bin'%step)
 print('done',n,best)
if __name__=='__main__':run()
