from common import *
import cv2
sys.path.insert(0,str(root.parents[1]/'tools'))
from za.material_maps import bake
from scipy.ndimage import gaussian_filter as blur
cv2.setNumThreads(3)
def smooth(t):
 a=np.clip(t,0,1).astype('f')
 return a*a*(3-2*a)
def gauss(v,s):return cv2.GaussianBlur(v,(0,0),s)
def guide(im):
 c=im.mean(2)
 return np.uint8(np.clip(128+2.7*(gauss(c,2)-gauss(c,20))+.6*(gauss(c,3)-c.mean()),0,255))
def register(ref,generated):
 # Estimate movement from broad features only. Avoid bending the original material.
 a,b=guide(ref),guide(generated)
 flow=cv2.calcOpticalFlowFarneback(a,b,None,.5,4,43,5,7,1.5,0)
 flow=gauss(flow,5)
 xy=np.indices(a.shape,dtype='f')[::-1].transpose(1,2,0)
 mapped=cv2.remap(generated,xy+np.clip(flow,-36,36),None,cv2.INTER_CUBIC,borderMode=cv2.BORDER_REFLECT_101)
 v=guide(mapped)
 confidence=gauss(smooth((47-abs(v.astype('f')-a))/37),6)
 return mapped,confidence
def blend(r):
 src,d=paths(r)
 w=width(r)
 base=Image.open(src/'esr.png').convert('RGB').resize((w,w),Image.Resampling.LANCZOS)
 padded=np.pad(np.array(base),((64,64),(64,64),(0,0)),mode='reflect')
 weight=np.ones(1152,dtype='f')
 weight[:128]=smooth(np.linspace(0,1,128));weight[-128:]=weight[:128][::-1]
 weights=weight[None,:]*weight[:,None]
 mix=np.zeros((w+128,w+128,4),dtype='f')
 for x,y in positions(r):
  local=mix[y:y+1152,x:x+1152]
  ref=padded[y:y+1152,x:x+1152].astype('f')
  g,trust=register(ref,arr(Image.open(d/f'tile_{x}_{y}.png')))
  local[:,:,:3]+=weights[:,:,None]*g
  local[:,:,3]+=weights*trust
 img=mix[64:-64,64:-64,:3]
 confidence=mix[64:-64,64:-64,3]
 pic(img).save(d/'registered.png')
 pic(255*confidence).save(d/'confidence.png')
def detail(r):
 src,d=paths(r)
 w=width(r);i=r['id']
 def resize(f):return Image.open(f).resize((w,w),Image.Resampling.BICUBIC)
 original=resize(src/'albedo.png')
 reference=Image.open(src/'esr.png').resize((w,w),Image.Resampling.LANCZOS)
 generated=Image.open(d/'registered.png')
 trust=Image.open(d/'confidence.png')
 mask=Image.open(src/'baked/mask.png').resize((w,w),Image.Resampling.BILINEAR)
 normal=resize(src/'normal.png');rough=resize(src/'roughness_candidate.png')
 results=[Image.new(mode,(w,w)) for mode in ('RGBA','RGB','L','L','L')]
 for top in range(0,w,384):
  start=max(0,top-96);end=min(w,top+384+96)
  def take(im):return arr(im.crop((0,start,w,end)))
  color=take(original)[:,:,:3]; prior=take(reference);g=take(generated)
  confidence=take(trust)/255
  m=take(mask)/255
  raw=take(normal);q=take(rough)
  # Recover source structure and add registered model detail from two spatial bands.
  freq=g.mean(2)
  fine=freq-gauss(freq,2.1)
  mid=gauss(freq,2.1)-gauss(freq,11)
  def bound(f,t):
   return np.tanh(f/np.sqrt(gauss(f*f,10)+t*t))
  high=bound(fine,3.8);medium=bound(mid,6.8)
  gain={1226:16,2161:17,1221:18,756:12}[i]
  signal=(high+.79*medium*(.25+.75*confidence))*gain
  signal-=gauss(signal,12)
  diff=prior-color
  restored=np.clip(diff-gauss(diff,9),-27,27)
  redetail=(g-gauss(g,4))
  hue=redetail-redetail.mean(2,keepdims=True)
  c=color+m[:,:,None]*(.88*restored+signal[:,:,None]*np.clip(.65+color/360,.67,1.16)+.27*np.clip(hue,-10,10))
  height=np.clip(.5+.32*high+.18*medium*confidence,.02,.98)
  nm,rg=bake(height,raw/255,q/255,.33 if i!=756 else .25,.058,mask=m)
  for im,v in zip(results,[c,255*nm,255*rg[:,:,0],height*255,m*255]):
   im.paste(pic(v[top-start:min(top+384,w)-start]),(0,top))
 results[0].putalpha(original.getchannel('A'))
 assert results[0].getchannel('A').tobytes()==original.getchannel('A').tobytes()
 for key,res in zip(names+['height','mask'],results):res.save(d/(key+'.png'),compress_level=2)
 for result,source in zip(results,[original,normal,rough]):
  assert np.array_equal(np.asarray(result)[:6],np.asarray(source)[:6])
  for box in [(0,0,6,w),(w-6,0,w,w),(0,w-6,w,w)]:
   assert result.crop(box).tobytes()==source.crop(box).tobytes()
 print('Done',i,w,flush=True)
if __name__=='__main__':
 for r in rows:
  src,d=paths(r)
  if not all((d/f'tile_{x}_{y}.png').exists() for x,y in positions(r)):continue
  budget()
  if not (d/'confidence.png').exists():blend(r)
  if not (d/'mask.png').exists() or 'redo' in sys.argv:detail(r)
