from common import *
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
emb=load_file(str(root/'dual.safetensors'))['prompts'].cuda()
print('Loaded',torch.cuda.memory_allocated()/2**30)
for j in [1,0]:
 r=rows[2]
 budget()
 src,_=paths(r)
 d=root/'dual'/['moss','rock'][j];d.mkdir(exist_ok=True,parents=True)
 w=width(r)
 # Start from the RealESRGAN source, before the first-pass grain was added.
 base=Image.open(src/'esr.png').convert('RGB').resize((w,w),Image.Resampling.LANCZOS)
 if j==1:
  from PIL import ImageOps
  base=ImageOps.colorize(base.convert('L'),black='#3c3936',white='#e1ddd2')
 padded=Image.fromarray(np.pad(np.array(base),((64,64),(64,64),(0,0)),mode='reflect'))
 for x,y in positions(r):
  f=d/f'tile_{x}_{y}.png'
  if f.exists():continue
  patch=padded.crop((x,y,x+1152,y+1152)).resize((1024,1024),Image.Resampling.LANCZOS)
  out=pipe(image=patch,prompt_embeds=emb[j:j+1],height=1152,width=1152,num_inference_steps=4,guidance_scale=1.,generator=torch.Generator('cuda').manual_seed(65182+j*400+x//1024+10*(y//1024))).images[0]
  assert out.size==(1152,1152) and np.std(arr(out))>3
  out.save(f)
  print(f.name,r['title'],'peak GiB',round(torch.cuda.max_memory_allocated()/2**30,2))
