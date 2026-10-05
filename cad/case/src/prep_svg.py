"""Strip KiCad layer SVGs (worksheet, holes, text) down to the board artwork used as textures."""
import re, os, xml.etree.ElementTree as ET, json
WORK = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'work')
NS='{http://www.w3.org/2000/svg}'
LAYERS={'fcu':('svg_fcu','C83434'),'fmask':('svg_fmask','D864FF'),'fsilk':('svg_fsilk','F2EDA1'),
        'bcu':('svg_bcu','4D7FC4'),'bmask':('svg_bmask','02FFEE'),'bsilk':('svg_bsilk','E8B2A7')}
num=re.compile(r'-?\d+\.\d+')
def rnd(s): return num.sub(lambda m: ('%.3f'%float(m.group())).rstrip('0').rstrip('.'), s)
def strip(el):
    for c in list(el):
        tag=c.tag.replace(NS,'')
        if tag in ('text','desc','title'): el.remove(c); continue
        strip(c)
        for a in ('d','cx','cy','r','points','x','y','width','height','transform'):
            if a in c.attrib: c.attrib[a]=rnd(c.attrib[a])
        if 'style' in c.attrib: c.attrib['style']=rnd(c.attrib['style'])
        c.attrib.pop('class',None)
out={}
for key,(d,col) in LAYERS.items():
    txt=open(os.path.join(WORK, d, 'cosmic-ray-detector.svg'),encoding='utf-8').read()
    txt=re.sub(r'<!DOCTYPE[^>]*>','',txt,flags=re.S)
    root=ET.fromstring(txt)
    keep=[]
    for g in list(root):
        tag=g.tag.replace(NS,'')
        if tag!='g': continue
        st=g.attrib.get('style','')
        if col.upper() not in st.upper(): continue
        strip(g)
        st=re.sub('#'+col,'CLR',st,flags=re.I)
        g.attrib['style']=rnd(' '.join(st.split()))
        keep.append(g)
    body=''.join(ET.tostring(g,encoding='unicode') for g in keep)
    body=body.replace('ns0:','').replace(':ns0','').replace('\n','')
    body=re.sub(r'\s+',' ',body)
    body=re.sub(r'\s*xmlns(:\w+)?="[^"]*"','',body)
    body=re.sub('#'+col,'CLR',body,flags=re.I)
    body=body.replace(' fill-opacity:1;','').replace(' stroke-opacity:1;','').replace(' " />','"/>').replace(' />','/>')
    out[key]=body
    print(key, len(txt), '->', len(body), 'groups', len(keep))
json.dump(out, open(os.path.join(WORK, 'svg_layers.json'),'w'))
