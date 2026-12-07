from mcp import M
import math,sys,json
m=M()
m.call('board_open',path='s3_sch.ctrlboard')
print(json.dumps(m.call('board_info'))[:500])
FIX={'J3':(3.81,3.81,90,'back'),'J4':(3.81,21.55,90,'back'),'J1':(3.5,11.41,270,'front'),'U3':(11.6,7.3,0,'front'),'L1':(11.9,13.6,90,'front'),
'U2':(18.6,12.6,0,'front'),'Y2':(18.6,6.6,0,'front'),'U1':(27.6,10.6,180,'front'),'Y1':(26.2,16.4,0,'front'),'U4':(35.4,16.0,0,'front'),'U5':(35.4,12.4,0,'front'),
'U7':(22.4,16.65,0,'front'),'U8':(35.0,6.9,0,'front'),'U6':(30.6,16.6,0,'front'),'J5':(41.3,7.1,0,'front'),'J6':(40.8,14.3,90,'front'),'D1':(38.3,9.4,0,'front')}
for ref,(x,y,r,s) in FIX.items(): m.call('footprint_update',reference=ref,x=x,y=y,rotation=r,side=s)
# pad sizes from the library
lib={}
def padsize(fp):
    if fp not in lib:
        r=m.call('library_list',filter=fp,limit=50)
        for x in r['footprints']:
            if x['name']==fp: lib[fp]=max(max(p['size']) for p in x['pads'])/2
    return lib.get(fp,0.5)
def boxes():
    out={}
    for f in m.call('footprint_list')['footprints']:
        h=padsize(f['footprint']); xs=[p['at'][0] for p in f['pads']]; ys=[p['at'][1] for p in f['pads']]
        x0,y0,x1,y1=min(xs)-h,min(ys)-h,max(xs)+h,max(ys)+h
        ms=(f.get('model') or {}).get('size')
        if ms and f['reference'] not in ('J3','J4','J1'):
            cx,cy=(x0+x1)/2,(y0+y1)/2
            w,hh=(ms[0],ms[1]) if (x1-x0)>=(y1-y0) or abs(ms[0]-ms[1])<0.01 else (ms[1],ms[0])
            if (x1-x0)<(y1-y0): w,hh=min(ms[0],ms[1]),max(ms[0],ms[1])
            else: w,hh=max(ms[0],ms[1]),min(ms[0],ms[1])
            x0,x1=min(x0,cx-w/2),max(x1,cx+w/2); y0,y1=min(y0,cy-hh/2),max(y1,cy+hh/2)
        out[f['reference']]=(x0,y0,x1,y1,f['side'],f)
    return out
B=boxes()
# body extents larger than pads
EXTRA={'L1':0.3,'J1':0.0,'U1':0.0}
def hit(a,b,gap): return not (a[2]+gap<=b[0] or b[2]+gap<=a[0] or a[3]+gap<=b[1] or b[3]+gap<=a[1])
placed={r:B[r] for r in FIX}
# through-hole parts block both sides
def obstacles(side):
    o=[]
    for r,b in placed.items():
        if b[4]==side or r in ('J3','J4'): o.append(b)
    return o
# header boxes: split into two rows are already bbox of both rows - fine (rows 1.27..3.81 and 19.01..21.55)
netpads={}
for r,b in B.items():
    for p in b[5]['pads']:
        netpads.setdefault(p['net'],[]).append((r,p['at']))
PWR={'GND','+3V3'}
HOME={'C1':'U1','C2':'U1','C3':'U1','C4':'U1','C5':'U1','C6':'U1','C19':'U2','C20':'U2','C21':'U2','C22':'U2','C16':'L1','C17':'L1','C23':'U4','C24':'U5','C25':'U6','C26':'U7','C27':'U8','C29':'D1','R10':'U7','R11':'U7','SW1':(14.5,16.9),'SW2':(31.5,6.0),'D2':'U3','D3':'U3','C13':'U3','C14':'U3'}
small=[r for r in B if r not in FIX]
def size(r):
    b=B[r]; return (b[2]-b[0])*(b[3]-b[1])
small.sort(key=lambda r:(not r.startswith('SW'),-size(r)))
def target(r):
    if r in HOME:
        h=HOME[r]
        if isinstance(h,tuple): return h
        b=placed[h]; return ((b[0]+b[2])/2,(b[1]+b[3])/2)
    pts=[]
    for p in B[r][5]['pads']:
        if p['net'] in PWR: continue
        for (o,at) in netpads.get(p['net'],[]):
            if o in placed: pts.append(at)
    if not pts: return (25,11)
    return (sum(p[0] for p in pts)/len(pts),sum(p[1] for p in pts)/len(pts))
def dims(r):
    b=B[r]; return (b[2]-b[0],b[3]-b[1])
GAP=0.3
def tryplace(r,side,tx,ty,R):
    w,h=dims(r); best=None
    obs=obstacles(side)
    step=0.25
    n=int(R/step)
    for rot,(ww,hh) in ((0,(w,h)),(90,(h,w))):
        for i in range(-n,n+1):
            for j in range(-n,n+1):
                x=tx+i*step; y=ty+j*step
                d=math.hypot(x-tx,y-ty)
                if d>R or (best and d>=best[0]): continue
                box=(x-ww/2,y-hh/2,x+ww/2,y+hh/2)
                if box[0]<9.9 and side=='front': continue
                if box[0]<0.6 or box[2]>42.6 or box[1]<5.0 or box[3]>17.8: continue
                if any(hit(box,o,GAP) for o in obs): continue
                best=(d,x,y,rot,box)
    return best
back=[]
for r in small:
    tx,ty=target(r)
    b=tryplace(r,'front',tx,ty,9.0 if not r.startswith('SW') else 30)
    side='front'
    if not b:
        side='back'; b=tryplace(r,'back',tx,ty,10); back.append(r)
    if not b: print('NO PLACE',r); continue
    d,x,y,rot,box=b
    m.call('footprint_update',reference=r,x=round(x,3),y=round(y,3),rotation=rot,side=side)
    placed[r]=(box[0],box[1],box[2],box[3],side,None)
    for p in B[r][5]['pads']:
        netpads[p['net']]=[e for e in netpads.get(p['net'],[]) if e[0]!=r]+[(r,[x,y])]
print('back side:',len(back),back)
m.call('board_save',path='s3_placed.ctrlboard')
m.call('render_3d',path='s3c_top.png',yaw=0,pitch=90,width=1600,height=900)

c=m.call('collisions_check'); print('collisions',c['count'])
m.call('render_3d',path='s3c_iso.png',yaw=-30,pitch=45,width=1400,height=900)
m.call('render_svg',path='s3c.svg')
