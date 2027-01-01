"""Offline material tools. All outputs go into new review directories."""
import argparse, os, shutil, subprocess, sys
from source import *
from PIL import Image
import numpy as np
from za.material_maps import bake, microdetail
os.environ['HF_HUB_OFFLINE']='1'
dusk=Path(sys.executable).parents[2]
model=Path(os.environ.get('SV_KLEIN',dusk/'klein'))
if not (model/'model_index.json').exists(): model=root/'models/flux2-klein-4b'

def check():
    import torch, accelerate, safetensors
    from diffusers import Flux2KleinPipeline
    from upscale import load_model
    assert torch.cuda.is_available()
    print(torch.cuda.get_device_name(),torch.__version__)
    assert json.loads((model/'model_index.json').read_text())['_class_name']=='Flux2KleinPipeline'
    assert sum(p.stat().st_size for p in model.rglob('*.safetensors'))==15964212614
    assert (root/'tools/texconv.exe').is_file()
    torch.set_num_threads(2)
    load_model(2,torch.device('cpu'),False)
    for h in sets['a2eb2e2e0d28532f'].values():
        if h in index: decode(h)
    print('Ready',len(sets),'sets. FLUX weights located, inference not run.')

def repair_opaque_bc7(file):
    """Only for fully opaque source images encoded as single-surface DX10 BC7."""
    data = bytearray(file.read_bytes())
    height, width = (int.from_bytes(data[i:i+4], 'little') for i in (12, 16))
    levels = int.from_bytes(data[28:32], 'little')
    if data[84:88] != b'DX10' or int.from_bytes(data[128:132], 'little') not in (98, 99):
        raise ValueError(f'Expected BC7 DX10 DDS: {file}')
    offset = 148
    changed = False
    for level in range(levels):
        end = offset + ((width+3)//4) * ((height+3)//4) * 16
        # Mode 6 shares each endpoint's low bit across RGBA. For 7-bit
        # alpha endpoints of 127, set both P-bits to make alpha exactly 255.
        for i in range(offset, end, 16):
            if data[i] & 0x7f != 0x40:
                continue
            if (data[i+6] & 0xfe) == 0xfe and (data[i+7] & 0x7f) == 0x7f:
                if not (data[i+7] & 0x80 and data[i+8] & 1):
                    block = Image.frombytes('RGBA', (4, 4), bytes(data[i:i+16]), 'bcn', 7)
                    if block.getextrema()[3] == (255, 255):
                        continue
                    data[i+7] |= 0x80
                    data[i+8] |= 1
                    changed = True
        mip = Image.frombytes('RGBA', (width, height), bytes(data[offset:end]), 'bcn', 7)
        if mip.getextrema()[3] != (255, 255):
            raise ValueError(f'Unexpected opacity loss in {file}, mip {level}')
        offset = end
        width, height = max(1, width//2), max(1, height//2)
    if offset != len(data):
        raise ValueError(f'Unexpected mip layout: {file}')
    if changed:
        file.write_bytes(data)

def encode(p,srgb):
    fmt='BC7_UNORM_SRGB' if srgb else 'BC7_UNORM'
    with Image.open(p) as src:
        opaque = src.convert('RGBA').getextrema()[3] == (255, 255)
    # Albedo PNG values are already sRGB. Treat both input and output as sRGB.
    flags = ['-srgb', '-bc', 'x'] if srgb else []
    subprocess.run([str(root/'tools/texconv.exe'),'-nologo','-nogpu','-m','0','-sepalpha',*flags,'-f',fmt,'-o',str(p.parent),str(p)],check=True)
    file=p.with_suffix('.dds')
    with file.open('rb') as f: header=f.read(148)
    if dll.dds_check(header,len(header),file.stat().st_size)!=0:raise ValueError(file)
    if opaque:
        repair_opaque_bc7(file)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('action',choices=['check','export','upscale','sample','bake','encode'])
    parser.add_argument('hash',nargs='?')
    parser.add_argument('--out',type=Path)
    parser.add_argument('--prompt')
    parser.add_argument('--height',type=Path)
    parser.add_argument('--png',type=Path)
    parser.add_argument('--mask',type=Path)
    parser.add_argument('--wrap',action='store_true')
    parser.add_argument('--strength',type=float,default=.3)
    parser.add_argument('--variation',type=float,default=0.)
    args=parser.parse_args()
    a,h,d=args.action,args.hash,args.out
    if a=='check':return check()
    if not d or h not in sets:parser.error('supply albedo hash and --out NEW_DIR')
    if shutil.disk_usage(root).free<40*2**30:raise RuntimeError('40 GiB free space reserve')
    if a=='export':return export(h,d)
    r=sets[h]
    if a=='encode':
        if not args.png:parser.error('use --png for path to reviewed PNG')
        if args.png.stem not in {r[k] for k in ('albedo_hash','normal_hash','roughness_candidate_hash') if len(r[k])==16}:parser.error('unexpected filename')
        d.mkdir(parents=True,exist_ok=False)
        dest=d/args.png.name
        shutil.copyfile(args.png,dest)
        return encode(dest,dest.stem==h)
    im=decode(h)
    d.mkdir(parents=True,exist_ok=False)
    if a=='bake':
        if not args.height:parser.error('supply a reviewed height map')
        from za.material_maps import field
        height=Image.open(args.height).convert('L')
        if height.width*im.height!=height.height*im.width:raise ValueError('aspect mismatch')
        n,q=r['normal_hash'],r['roughness_candidate_hash']
        if n not in index or q not in index or index[n][4]!=0x1e01 or index[q][4]!=0x1d01:
            raise ValueError('requires reviewed BC5 + BC4 pair')
        def data(x):
            if x.width*im.height!=x.height*im.width:raise ValueError('map layout mismatch')
            return np.asarray(x.resize(height.size,Image.Resampling.BICUBIC),dtype='f')/255
        mask=field(args.mask,height.size,'L',Image.Resampling.BILINEAR) if args.mask else None
        result=bake(data(height),data(decode(n)),data(decode(q)),args.strength,args.variation,args.wrap,mask=mask)
        for key,x in zip((n,q),result):
            Image.fromarray(np.rint(x*255).astype('uint8')).save(d/(key+'.png'))
        return
    import torch
    if a=='sample':
        if not args.prompt:parser.error('supply --prompt for material detail')
        from diffusers import Flux2KleinPipeline
        pipe=Flux2KleinPipeline.from_pretrained(str(model),torch_dtype=torch.bfloat16,local_files_only=True)
        pipe.enable_model_cpu_offload()
        prompt=args.prompt+' Seamless orthographic material sample, flat diffuse light, no cast shadows or perspective.'
        out=pipe(prompt=prompt,width=1024,height=1024,num_inference_steps=4,guidance_scale=1.,generator=torch.Generator('cuda').manual_seed(48372)).images[0]
        out.save(d/'sample.png')
        return
    import upscale
    device=torch.device('cuda')
    net=upscale.load_model(2,device,True)
    result=Image.new('RGB',(im.width*2,im.height*2))
    for y in range(0,im.height,384):
        for x in range(0,im.width,384):
            l,t=max(0,x-48),max(0,y-48)
            patch=im.crop((l,t,min(im.width,x+432),min(im.height,y+432))).convert('RGB')
            arr=np.asarray(patch)[:,:,::-1].copy()
            tile=Image.fromarray(upscale.upscale_batch(net,arr[None],device,True,2)[0][:,:,::-1])
            result.paste(tile.crop(((x-l)*2,(y-t)*2,(min(x+384,im.width)-l)*2,(min(y+384,im.height)-t)*2)),(x*2,y*2))
    result.putalpha(im.getchannel('A').resize(result.size,Image.Resampling.BILINEAR))
    result.save(d/(h+'.png'))
if __name__=='__main__':main()
