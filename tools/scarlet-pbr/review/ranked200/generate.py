import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'top25'))
from families import *
root=batch
folder=dest

import torch,gguf
from diffusers import GGUFQuantizationConfig,Flux2Transformer2DModel,Flux2KleinPipeline,FlowMatchEulerDiscreteScheduler,AutoencoderKLFlux2
from safetensors.torch import load_file
dtype=torch.bfloat16
quant=GGUFQuantizationConfig(compute_dtype=dtype)
gfile=model/'flux-2-klein-9b-Q5_K_M.gguf'
print(torch.cuda.get_device_name(),gfile)
net=Flux2Transformer2DModel.from_single_file(str(gfile),config=str(model),subfolder='transformer',local_files_only=True,quantization_config=quant,torch_dtype=dtype)
assert net.config.joint_attention_dim==12288 and net.config.num_single_layers==24
assert not any(v.is_meta for v in net.parameters())
net=net.to('cuda')
vae=AutoencoderKLFlux2.from_pretrained(Path(os.environ['SV_KLEIN'])/'vae',torch_dtype=dtype,local_files_only=True).to('cuda')
sched=FlowMatchEulerDiscreteScheduler.from_pretrained(model/'scheduler',local_files_only=True)
pipe=Flux2KleinPipeline(scheduler=sched,vae=vae,text_encoder=None,tokenizer=None,transformer=net,is_distilled=True)
pipe.set_progress_bar_config(disable=True)
emb=load_file(str(root/'prompts.safetensors'))['prompts'].cuda()
print('Loaded',torch.cuda.memory_allocated()/2**30)
def render(path,idx,seed,patch=None):
 if path.exists():return
 budget()
 output=pipe(image=patch,prompt_embeds=emb[idx:idx+1],height=1152,width=1152,num_inference_steps=4,guidance_scale=1.,generator=torch.Generator('cuda').manual_seed(seed)).images[0]
 assert output.size==(1152,1152) and arr(output).std()>.35
 output.save(path)
 print(path.parent.name,path.name,round(torch.cuda.max_memory_allocated()/2**30,2),flush=True)

import time
def saveTile(d,x,y,idx,seed,patch):
 p=d/f'tile_{x}_{y}.png'
 if p.exists():
  try:
   with Image.open(p) as im:im.verify()
   return
  except Exception:raise RuntimeError('Damaged tile '+str(p))
 tmp=d/f'tile_{x}_{y}.part.png'
 if tmp.exists():tmp.rename(d/f'incomplete_{time.time_ns()}.png')
 render(tmp,idx,seed,patch);tmp.replace(p)
for i in range(26,201):
 d=dest(i)
 if (d/'ready').exists():continue
 if direct(i):
  w,h=dims(i)
  im=Image.open(d/'esr.png').resize((w,h),Image.Resampling.LANCZOS)
  alpha=Image.open(d/'albedo.png').convert('RGBA').getchannel('A').resize(im.size)
  if alpha.getextrema()[0]<200:
   bg=Image.new('RGB',im.size,(114,114,114));bg.paste(im,mask=alpha);im=bg
  padded=Image.fromarray(np.pad(np.array(im),((64,max(64,1088-h)),(64,max(64,1088-w)),(0,0)),mode='reflect'))
  for x,y in blocks(i):
   patch=padded.crop((x,y,x+1152,y+1152)).resize((1024,1024),Image.Resampling.LANCZOS)
   saveTile(d,x,y,list(terms).index(group[i]),97845+i*100+x//1024+10*(y//1024),patch)
 (d/'generated').touch()
 print(time.strftime('%H:%M:%S'),i,'generated',flush=True)
