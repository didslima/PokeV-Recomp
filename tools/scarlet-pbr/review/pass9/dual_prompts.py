from common import *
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
 emb=Flux2KleinPipeline._get_qwen3_prompt_embeds(net,tok,["Reconstruct this same top-down material scan with sharply resolved dense olive green cushion moss. Keep the exact outlines of the bare gray rock patches and the green patches. Show many tiny delicate moss fronds and fine fibrous tips, uneven natural tufts, no large leaves, no flowers, no grass, no cast shadows, uniform diffuse lighting. Keep the identical framing and scale, flat albedo texture.", "Restore the exact same gray weathered limestone texture, revealing fine pores, irregular flaky mineral grains, tiny eroded pits, pale flecks, short hairline fissures and fine crystalline inclusions throughout the exposed stone. Keep the same surface contours and scale. Dry bare rock only, no plants, no moss, no pebbles, no dramatic cracks. Orthographic albedo texture scan, evenly lit diffuse light, no cast shadows or perspective."],device='cuda')
 assert emb.shape==(2,512,12288) and torch.isfinite(emb).all()
 print('encoded',emb.shape,torch.cuda.max_memory_allocated()/2**30)
 save_file({'prompts':emb.cpu()},str(root/'dual.safetensors'))
