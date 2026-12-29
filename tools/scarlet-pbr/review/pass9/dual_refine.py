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
def blend(r,layer):
 src,_=paths(r);d=root/"dual"/layer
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
  tile=arr(Image.open(d/f'tile_{x}_{y}.png'))
  if layer=='rock':
   g,trust=tile,.9
  else:
   g,trust=register(ref,tile)
  local[:,:,:3]+=weights[:,:,None]*g
  local[:,:,3]+=weights*trust
 img=mix[64:-64,64:-64,:3]
 confidence=mix[64:-64,64:-64,3]
 pic(img).save(d/'registered.png')
 pic(255*confidence).save(d/'confidence.png')

r=rows[2]
src,_=paths(r)
out=root/'dual'
for layer in ['rock','moss']:
 if layer=='rock' or not (out/layer/'registered.png').exists():blend(r,layer)
w=2048
def res(k):return Image.open(src/(k+'.png')).resize((w,w),Image.Resampling.BICUBIC)
orig=res('albedo');base=arr(orig)[:,:,:3]
esr=arr(res('esr'))
red,green,blue=base.transpose(2,0,1)
# The bare stone is warmer, less saturated, and lower in green than the moss.
coverage=smooth((gauss((red-green)*.82-(green-blue)*.18,3)+7)/13)
y,x=np.ogrid[:w,:w]
edge=smooth((np.minimum(np.minimum(x,w-x-1),np.minimum(y,w-y-1))-7)/17)
def bands(layer):
 g=arr(Image.open(out/layer/'registered.png')).mean(2)
 trust=arr(Image.open(out/layer/'confidence.png'))/255
 a=g-gauss(g,2.4); b=gauss(g,2.4)-gauss(g,13)
 def norm(v,eps):return np.tanh(v/np.sqrt(gauss(v*v,13)+eps**2))
 hi=norm(a,3.8);mid=norm(b,6)*(.4+.6*trust)
 signal=(hi+.85*mid)*17
 return signal-gauss(signal,15),hi*.34+mid*.2
rock,rh=bands('rock');moss,mh=bands('moss')
mix=coverage*rock+(1-coverage)*moss
height=np.clip(.5+rh*coverage+mh*(1-coverage),.025,.975)
detail=esr-base
color=base+edge[:,:,None]*(.82*np.clip(detail-gauss(detail,10),-24,24)+mix[:,:,None]*np.clip(.67+base/340,.7,1.15))
a=pic(color);a.putalpha(orig.getchannel('A'))
n=res('normal');q=res('roughness_candidate')
nm,rg=bake(height,arr(n)/255,arr(q)/255,.34,.061,mask=edge)
for name,im,ref in zip(names,[a,pic(nm*255),pic(rg[:,:,0]*255)],[orig,n,q]):
 assert im.size==(2048,2048)
 for box in [(0,0,w,8),(0,0,8,w),(w-8,0,w,w),(0,w-8,w,w)]:
  assert im.crop(box).tobytes()==ref.crop(box).tobytes()
 im.save(out/(name+'.png'))
assert orig.getchannel('A').tobytes()==a.getchannel('A').tobytes()
pic(coverage*255).save(out/'rock-mask.png')
Image.fromarray(np.rint((.5+edge*(height-.5))*65535).astype('uint16')).save(out/'height.png')
for label,im in [('original',orig),('previous',Image.open(root/'1221/albedo.png')),('new',a)]:
 v=arr(im.convert('L'));freq=v-gauss(v,2)
 print(label,'high frequency std (rock, moss)',[round(float(freq[m].std()),2) for m in (coverage>.9,coverage<.1)])
print('rock coverage',coverage.mean(),'color mean shift',(arr(a)[:,:,:3]-base).mean((0,1)))
