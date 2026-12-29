import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'top25'))
from families import *
root=batch
folder=dest
prompts=['Restore this exact image. Sharpen the natural detail of fine tightly woven uniform fabric, soft textile fibers on cloth, smooth leather, preserve all skin and insignia. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of weathered stone blocks, eroded joints, chipped edges and rough stone grain, preserve all masonry lines. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of short blades of grass and wild clover growing among grit, finely detailed turf. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of rough tree bark with irregular longitudinal ridges, tiny cracks, moss only where already present. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of individual leaves with delicate branching veins, twigs with wood fibers, keep cutout gaps and silhouette. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of thin colored flower petals and petals with delicate ribs, green leaves with veins, maintain each outline and count. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of natural stone surface with tiny mineral flecks and stratified rock fractures. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of coarse dry earth, granular sand, fine stone chips and small gravel. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of long grain and delicate pores in aged timber, fine streaks and fibers parallel to the boards. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of ceramic roof tiles with subtle mineral glaze, fine worn grain, maintain all seams and tile positions. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of fine brushed metal with subtle wear, unchanged painted areas. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of fine grained glazed ceramic, restrained subtle speckles. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of fine matte lime render, tiny specks of aggregate and plaster pores. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.', 'Restore this exact image. Sharpen the natural detail of weathered building surfaces, stone and painted masonry, fine material pores and grain, all UV islands separate. Orthographic diffuse albedo, even lighting, no baked shadows, no highlights, no new objects or letters. Keep all colors, forms, scale, gaps, boundaries and UV placement unchanged.']
import gguf,torch
from transformers import Qwen3Config,Qwen3Model,Qwen2TokenizerFast
from diffusers import Flux2KleinPipeline
from diffusers.quantizers.gguf.utils import GGUFLinear,GGUFParameter
from safetensors.torch import save_file
from accelerate import init_empty_weights
dtype=torch.bfloat16
cfg=Qwen3Config.from_pretrained(model/'text_encoder')
# Klein uses Qwen hidden states 9, 18 and 27. Keep an extra layer so 27 stays pre-final-norm.
mapping=gguf.get_tensor_name_map(gguf.MODEL_ARCH.QWEN3,cfg.num_hidden_layers)
cfg.num_hidden_layers=28
cfg.layer_types=cfg.layer_types[:28]
with init_empty_weights():
 net=Qwen3Model(cfg)
reader=gguf.GGUFReader(str(model/'Qwen3-8B-Q4_K_M.gguf'))
weights={t.name:t for t in reader.tensors}
for key,param in list(net.named_parameters()):
 name=mapping.get_name('model.'+key,try_suffixes=('.weight',))
 t=weights[name]
 sub,field=key.rsplit('.',1)
 layer=net.get_submodule(sub)
 if isinstance(layer,torch.nn.Linear) and t.tensor_type not in (gguf.GGMLQuantizationType.F32,gguf.GGMLQuantizationType.F16):
  mod=GGUFLinear(layer.in_features,layer.out_features,compute_dtype=dtype,device='meta')
  mod.weight=GGUFParameter(torch.from_numpy(t.data.copy()).cuda(),quant_type=t.tensor_type)
  assert tuple(mod.weight.quant_shape)==tuple(param.shape),(name,mod.weight.quant_shape,param.shape)
  parent,attr=sub.rsplit('.',1)
  setattr(net.get_submodule(parent),attr,mod)
 else:
  if sub=='embed_tokens':
   val=torch.empty(param.shape,device='cuda',dtype=dtype)
   for i in range(0,param.shape[0],2048):
    val[i:i+2048].copy_(torch.from_numpy(gguf.dequantize(t.data[i:i+2048],t.tensor_type)))
  else:val=torch.from_numpy(gguf.dequantize(t.data,t.tensor_type).copy()).to('cuda',dtype=dtype)
  assert val.shape==param.shape
  setattr(layer,field,torch.nn.Parameter(val,requires_grad=False))
net.eval()
for mod in net.modules():
 for k,b in mod.named_buffers(recurse=False):setattr(mod,k,b.cuda())
tok=Qwen2TokenizerFast.from_pretrained(model/'tokenizer',local_files_only=True)
with torch.inference_mode():
 chunks=[]
 for j in range(0,len(prompts),3):
  emb=Flux2KleinPipeline._get_qwen3_prompt_embeds(net,tok,prompts[j:j+3],device='cuda')
  chunks.append(emb.cpu())
 emb=torch.cat(chunks)
 assert emb.shape==(len(prompts),512,12288) and torch.isfinite(emb).all()
 print('encoded',emb.shape,torch.cuda.max_memory_allocated()/2**30)
 save_file({'prompts':emb.cpu()},str(root/'prompts.safetensors'))
