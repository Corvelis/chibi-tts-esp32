import numpy as np, onnxruntime as ort
from scipy.signal import resample_poly
import os,glob,torch,onnx,collections
torch.set_num_threads(2)
path=os.environ['CAMP_ONNX']
proto=onnx.load(path)
from onnx2torch import convert
proto=onnx.shape_inference.infer_shapes(proto,data_prop=True)
for n in proto.graph.node:
 if n.op_type=='BatchNormalization':
  info=onnx.helper.make_tensor_value_info(n.input[0],onnx.TensorProto.FLOAT,[None]*(2 if 'dense' in n.name else 3))
  for v in proto.graph.value_info:
   if v.name==n.input[0]:v.CopyFrom(info);break
  else:proto.graph.value_info.append(info)
m=convert(proto).eval().requires_grad_(False)
import torchaudio
import torch.nn.functional as F
def vector(x):
 y=torchaudio.functional.resample(x,24000,16000)
 feat=torchaudio.compliance.kaldi.fbank(y[None],sample_frequency=16000,num_mel_bins=80,dither=0)
 return F.normalize(m((feat-feat.mean(0,keepdim=True))[None]),dim=-1)[0]
def camp():
 p=path
 op=ort.SessionOptions();op.intra_op_num_threads=2;op.inter_op_num_threads=1
 return ort.InferenceSession(p,op,providers=['CPUExecutionProvider'])
def emb(session,x,s=24000):
 x=resample_poly(x,16000//np.gcd(s,16000),s//np.gcd(s,16000)).astype(np.float32)
 mat=torchaudio.compliance.kaldi.fbank(torch.from_numpy(x[None]),sample_frequency=16000,num_mel_bins=80,dither=0)
 feat=mat-mat.mean(0,keepdim=True)
 z=session.run(None,{'x':feat[None].numpy()})[0].flatten()
 assert np.isfinite(z).all()
 return z/np.linalg.norm(z)
