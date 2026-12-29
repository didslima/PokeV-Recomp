"""Read a single material from the local inventory. No game installation needed."""
from pathlib import Path
import ctypes as c, csv, json, sys
from PIL import Image
root=Path(__file__).resolve().parents[1]
src=root/'source'
index=json.loads((src/'index.json').read_text(encoding='utf8'))
dll=c.CDLL(str(root/'tools/hd_native.dll'))
dll.tex_hash.argtypes=[c.c_char_p,c.c_uint64]
dll.tex_hash.restype=c.c_uint64
dll.deswizzle.argtypes=[c.c_char_p,c.c_uint64,c.c_char_p,c.c_uint32,c.c_uint32,c.c_uint32]
dll.deswizzle.restype=None
dll.dds_check.argtypes=[c.c_char_p,c.c_uint64,c.c_uint64]
with (src/'Material-sets.csv').open(encoding='utf-8-sig',newline='') as f:
    sets={r['albedo_hash']:r for r in csv.DictReader(f)}

def raw(h):
    pos,size,*_=index[h]
    with (src/'textures.bin').open('rb') as f:
        f.seek(pos)
        b=f.read(size)
    if len(b)!=size or '%016x'%dll.tex_hash(b,size)!=h:
        raise ValueError('bad source '+h)
    return b

def decode(h):
    pos,size,w,y,fmt,bh,layers,depth,name=index[h]
    if layers!=1 or depth!=1:
        raise ValueError('array or volume requires explicit slice handling '+name)
    mode,kind,block={0x2006:('RGBA',7,16),0x2001:('RGBA',7,16),
                     0x1e01:('RGB',5,16),0x1d01:('L',4,8),
                     0x1a06:('RGBA',1,8),0x1c06:('RGBA',3,16)}[fmt]
    row=((w+3)//4)*block
    rows=(y+3)//4
    buf=c.create_string_buffer(row*rows)
    dll.deswizzle(raw(h),size,buf,row,rows,bh)
    return Image.frombytes(mode,(w,y),buf.raw,'bcn',kind)

def export(h,d):
    r=sets[h]
    d.mkdir(exist_ok=False,parents=True)
    (d/'metadata.json').write_text(json.dumps(r,indent=2))
    for k,v in r.items():
        if k.endswith('_hash') and len(v)==16:
            if v not in index: print('Unavailable',k,v);continue
            try: im=decode(v)
            except (KeyError,ValueError) as err:
                if k=='albedo_hash': raise
                print('Manual review',k,v,err);continue
            im.save(d/(k[:-5]+'.png'))

if __name__=='__main__':
    if sys.argv[1]=='verify':
        for h in index: raw(h)
        print(len(index),'source hashes OK')
    else:
        export(sys.argv[1],Path(sys.argv[2]))
