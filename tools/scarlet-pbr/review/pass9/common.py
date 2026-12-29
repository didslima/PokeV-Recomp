from pathlib import Path
import numpy as np, json, os, shutil,sys
from PIL import Image,ImageDraw,ImageFont
root=Path(__file__).resolve().parent
folio=root.parent/'folio'
model=root.parents[1]/'models/klein9q'
rows=json.loads((folio/'inventory.json').read_text())[:4]
names=['albedo','normal','roughness_candidate']
def arr(x):return np.array(x,dtype='f')
def pic(x):return Image.fromarray(np.rint(np.clip(x,0,255)).astype('uint8'))
def budget():
 if shutil.disk_usage(root).free<43*2**30:raise RuntimeError('Free space reserve')
def width(r):return 2048
def paths(r):
 d=root/str(r['id']);d.mkdir(exist_ok=True)
 return folio/str(r['id']),d
def positions(r):
 w=width(r)
 return [(x,y) for y in range(0,w,1024) for x in range(0,w,1024)]
descs={1226:'a dry riverbed of rounded gray stones, fine mineral inclusions, sharp granular sand in the spaces, irregular weathered pebbles. Retain the exact size, outlines, location and number of the individual pebbles',
2161:'a weathered warm red brick wall with rough fired clay, minute pores, crumbling pale lime mortar, chipped brick edges. Preserve every single mortar line, the precise brick layout and color of each brick',
1221:'patches of rich olive green velvety carpet moss on weathered stone, individual tiny moss shoots and fine radial leaflets, subtly clumped fibers. Preserve exact boundaries of moss and bare stone, no flowers, no grass, no large leaves',
756:'a warm honey oak floor, parallel vertical boards with distinct fine flowing longitudinal grain and tiny elongated wood pores. Preserve every original board joint in place, keep all wood grain vertical. No new seams or knots'}
def prompt(r):
 return 'Restore this exact image as a highly detailed, sharp photogrammetry albedo texture of '+descs[r['id']]+'. Same overhead orthographic viewpoint, scale, geometry, composition and colors. Reveal authentic fine surface structure. Flat even diffuse illumination. No directional lighting, cast shadows, highlights, perspective, frames or text.'
