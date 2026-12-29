from common import *
import re, collections, hashlib
batch=root.parent/'ranked200'
ranked=list(csv.DictReader((root.parent/'Observed-top200.csv').open(encoding='utf-8-sig')))
def dest(i):return batch/f'{i:03}'
def dims(i):
 w,h=map(int,ranked[i-1]['resolution'].split('x'))
 return (2048*w//max(w,h),2048*h//max(w,h))
# Classification after checking each contact sheet. No synthetic anatomy or lettering.
groups={
 'protected':[37,38,73,74,80,85,109,116,129,131,153,168,172,174,175,182,184,185,191],
 'print':[46,65,75,86,124,125,187,194],
 'distant':[51,52,57,58,76,81,92,120,134,151,179,181],
 'fabric':[55,60,82,132,183,190],
 'paving':[26,66,67,69,71,79,95,96,127,142,143,157,158,162,163,166],
 'grass':[27,39,165,170],
 'bark':[28,31,33,50,62,90,91,123,178],
 'foliage':[29,30,35,36,40,42,68,93,138,152,160,169,171,173,176,189,193],
 'blossom':[53,59,63,64,70,144],
 'rock':[34,43,45,49,54,78,117,148,149,192],
 'earth':[44,61,133,145,150],
 'wood':[87,88,118,121,139,154,177,180],
 'roof':[41,47,84,94,105,130,146,147,159,195],
 'metal':[119,122,196],
 'tile':[108,110,111,112],
 'plaster':[32,72,77,126,135,141,156,161,186,188,197]}
group={i:k for k,ids in groups.items() for i in ids}
for i in range(26,201):group.setdefault(i,'facade')
terms=dict(fabric='fine tightly woven uniform fabric, soft textile fibers on cloth, smooth leather, preserve all skin and insignia',paving='weathered stone blocks, eroded joints, chipped edges and rough stone grain, preserve all masonry lines',grass='short blades of grass and wild clover growing among grit, finely detailed turf',bark='rough tree bark with irregular longitudinal ridges, tiny cracks, moss only where already present',foliage='individual leaves with delicate branching veins, twigs with wood fibers, keep cutout gaps and silhouette',blossom='thin colored flower petals and petals with delicate ribs, green leaves with veins, maintain each outline and count',rock='natural stone surface with tiny mineral flecks and stratified rock fractures',earth='coarse dry earth, granular sand, fine stone chips and small gravel',wood='long grain and delicate pores in aged timber, fine streaks and fibers parallel to the boards',roof='ceramic roof tiles with subtle mineral glaze, fine worn grain, maintain all seams and tile positions',metal='fine brushed metal with subtle wear, unchanged painted areas',tile='fine grained glazed ceramic, restrained subtle speckles',plaster='fine matte lime render, tiny specks of aggregate and plaster pores',facade='weathered building surfaces, stone and painted masonry, fine material pores and grain, all UV islands separate')
reuse={35:5,170:4}
def blocks(i):
 w,h=dims(i)
 return [(x,y) for x in range(0,w,1024) for y in range(0,h,1024)]
def tile_padding(length):
 # Each 1024-pixel tile needs a 64-pixel halo on both sides.
 return (64,64+(-length)%1024)
def direct(i):return i not in reuse and group[i] in terms
