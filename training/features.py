"""Features for the FULL-teacher students."""
import torch

def pack(r):
    length,t,phone,pitch = r[:,:4].T
    pos=(t+.5)/length
    left=t.clamp(max=4)/4
    right=(length-1-t).clamp(max=4)/4
    meta=torch.stack([pos*2-1,4*pos*(1-pos),torch.log1p(length)-2,1-left,1-right,t==0,t==length-1,
        phone<8,(phone>=8)&(phone<=12),phone>=18,phone==1,phone==2,phone==35,
        torch.cos(torch.pi*pos),torch.sin(2*torch.pi*pos),torch.cos(2*torch.pi*pos)],1)*2
    return torch.cat((r[:,4:580],meta,torch.log(pitch[:,None]/400),r[:,580:]),1)
