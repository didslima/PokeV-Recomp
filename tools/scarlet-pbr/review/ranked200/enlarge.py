import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'top25'))
from families import *
root=batch
folder=dest

import torch,upscale
net=upscale.load_model(2,torch.device('cuda'),True)
for i in range(26,201):
 if i in reuse or group[i]=="protected":continue
 d=folder(i)
 if (d/'esr.png').exists():continue
 im=Image.open(d/'albedo.png').convert('RGB')
 a=np.array(im)[:,:,::-1].copy()
 result=upscale.upscale_batch(net,a[None],torch.device('cuda'),True,2)[0]
 Image.fromarray(result[:,:,::-1]).save(d/'esr.png')
 print(i,flush=True)
