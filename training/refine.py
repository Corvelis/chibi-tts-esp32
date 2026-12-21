from pathlib import Path
import sys,os,random,struct
from train import *
import train
root=Path.cwd()
from speaker import vector, emb, camp
from chibi_tts import config as cfg
from chibi_tts.losses import SpectralLoss
from chibi_tts import infer
from chibi_tts.model import SourceFilter
os.chdir(root)
torch.manual_seed(97)
rng=random.Random(97)
session=camp()
c,_=cfg.read(Path(os.environ['TTS_CONFIG_DIR']))
torch.set_num_threads(2)
class Slice(nn.Module):
 def __init__(self,x,y):
  super().__init__()
  self.part=slice(x,y)
 def forward(self,x):return x[...,self.part]
voc=SourceFilter(c).eval()
voc.harmonic=Slice(0,98)
voc.noise=Slice(98,134)
spec=SpectralLoss(24000)
def entries(path):
 buf=path.read_bytes()
 k=0
 while k<len(buf):
  n,=struct.unpack_from('i',buf,k);k+=4
  lens=[];enc=[];targets=[];extra=[];refs=[];idx=0
  for i in range(n):
   id,ln=struct.unpack_from('ii',buf,k);k+=8
   enc.append(np.frombuffer(buf,'<f2',192,k));k+=384
   m=min(ln,4 if id<8 else 7)
   if m:
    lens.append((i,ln,m))
    targets.append(np.frombuffer(buf,'<f2',m*135,k).reshape(m,135))
    k+=270*m
    for j in range(m):
     t=0 if m==1 else (j*(ln-1)+(m-1)//2)//(m-1)
     extra.append((ln,t,id))
  indices=[];lo=[];hi=[];frac=[]
  for j,(i,ln,m) in enumerate(lens):
   indices.extend([(i,lens[j-1][0] if j else 0,lens[j+1][0] if j+1<len(lens) else n-1)]*m)
   for t in range(ln):
    h=t*(m-1)/max(1,ln-1)
    lo.append(idx+int(h));hi.append(idx+min(m-1,int(h)+1));frac.append(h-int(h))
   idx+=m
  a=torch.tensor(np.stack(enc),dtype=torch.float32)
  y=torch.tensor(np.concatenate(targets),dtype=torch.float32)
  raw=torch.cat((torch.tensor(extra),y[:,:1],a[torch.tensor(indices)].flatten(1),y[:,1:]),1)
  yield pack(raw),torch.tensor(lo),torch.tensor(hi),torch.tensor(frac)[:,None],lens[0][1],lens[-1][1]
def load():
 net=Student('base')
 buf=Path('base.bin').read_bytes();k=0
 for layer in [net.proj,*net.layers]:
  n=layer.weight.numel();m=layer.bias.numel()
  w=torch.tensor(np.frombuffer(buf,'i1',n,k).reshape(m,-1)).float()
  bias=torch.tensor(np.frombuffer(buf,'<f4',m,k+n))
  s=torch.tensor(np.frombuffer(buf,'<f4',m,k+n+4*m))
  layer.weight.data.copy_(w*s[:,None]);layer.bias.data.copy_(bias)
  k=(k+n+8*m+15)&~15
 assert k==len(buf)
 return net
def wav(a,lo,hi,frac,lead,trail,seed):
 f0=(400*a[:,0].detach().exp()).clamp(50,1100)
 f0=torch.lerp(f0[lo],f0[hi],frac[:,0])
 h=torch.lerp(a[lo,1:],a[hi,1:],frac)
 length=torch.tensor([len(h)])
 noise=infer.noise(length,c.hop,seed)
 phase=infer.harmonic_phase(c,torch.tensor([0]),length,len(h),seed,(0.,))
 w=voc(h[None],f0[None],length,noise=noise,harmonic_phase=phase)
 return w*infer.edge_gain(torch.tensor([lead]),torch.tensor([trail]),length,w.size(1),c.hop)
def run():
 guard()
 data=[]
 for path in sorted(Path('.').glob('shard??.bin')):
  for j,entry in enumerate(entries(path)):
   if 120<=len(entry[1])<=375:data.append(entry)
   if j>=91:break
 rng.shuffle(data)
 model=load()
 train.xm=torch.zeros(192);train.ym=torch.zeros(135);train.ys=torch.ones(135)
 scale=torch.cat([r[0][:,592:] for r in data]).std(0).clamp_min(.0001)
 opt=torch.optim.AdamW(model.parameters(),lr=3e-5,betas=(.9,.98))
 print('available',len(data))
 start=time.monotonic()
 for i,(a,*rest) in enumerate(data[:2 if "--smoke" in sys.argv else 350],1):
  guard()
  opt.zero_grad(set_to_none=True)
  pred=model(a);t=a[:,592:]
  v=wav(pred,*rest,i);w=wav(t,*rest,i)
  # Interpolated teacher envelopes at the same endpoints as the student.
  sim=1.-vector(v[0]+1e-5*torch.randn_like(v[0]))@torch.tensor(emb(session,w[0].numpy()))
  err=(pred-t)/scale
  param=(wt*(err.square()+.12*err.abs())).mean()
  mel=(spec.log_mel(v)-spec.log_mel(w)).abs().mean()
  loss=param+1.5*sim+.45*mel
  loss.backward()
  if not torch.isfinite(torch.nn.utils.clip_grad_norm_(model.parameters(),3)):
   print('nonfinite gradient skipped',i)
   continue
  opt.step()
  if i%50==0 or i==1:print(i,round(time.monotonic()-start,2),param.item(),sim.item(),mel.item())
  if i in (150,350) or ("--smoke" in sys.argv and i==2):
   train.root=Path('refining');train.root.mkdir(exist_ok=True);model.export('base')
   Path('refining/base.bin').rename('wave%d.bin'%i)
if __name__=='__main__':run()
