# Drawing helpers for a wired schematic through the ctrlBOARD MCP server.
# Coordinates are in grid units of 2.54 mm.
exec(open('defs.py').read())
U=2.54
want={}                      # net -> set of "ref.pin": what is meant
def N(net,*pins): want.setdefault(net,set()).update(pins)
cnt={}
def newref(prefix):
    cnt[prefix]=cnt.get(prefix,0)+1; return f'{prefix}{cnt[prefix]}'
def place(sym,ref,x,y,rot=0,value='',fp=None,mirror=False,**fields):
    a=dict(symbol=sym,x=x*U,y=y*U,reference=ref,rotation=rot)
    if value: a['value']=value
    if fp: a['footprint']=fp
    if mirror: a['mirror']=True
    if fields: a['fields']=fields
    r=m.call('sch_place',**a)
    return {p['number']:(round(p['at'][0]/U,3),round(p['at'][1]/U,3)) for p in r['pins']}
def seg(a,b):
    if a!=b: m.call('sch_wire',points=[[a[0]*U,a[1]*U],[b[0]*U,b[1]*U]])
def path(*pts):
    for a,b in zip(pts,pts[1:]): seg(a,b)
def lab(pt,net): m.call('sch_label',net=net,x=pt[0]*U,y=pt[1]*U)
GL=[None]
def glevel(y): GL[0]=y
def gnd(pt):
    if GL[0] is not None and pt[1]>GL[0]:
        seg(pt,(pt[0],GL[0])); pt=(pt[0],GL[0])
    place('GND',newref('#G'),pt[0],pt[1])
def pwr(pt,net='+3V3'): place('PWR',newref('#P'),pt[0],pt[1],value=net)
FP={'R':'R_0402','C':'C_0402','L':'L_0402','D':'SOD-123','LED':'LED_0402'}
def vpart(sym,value,top,nettop,netbot,fp=None,prefix=None,rot=0):
    """A two-pin part standing upright with one pin at `top`; returns (ref, bottom point)."""
    ref=newref(prefix or ('LED' if sym=='LED' else sym[0] if sym in FP else 'D'))
    p=place(sym,ref,0,0,rot,value,fp or FP.get(sym))          # find the pin offsets first
    hi=max(p,key=lambda k:p[k][1]); lo=min(p,key=lambda k:p[k][1])
    m.call('sch_update',reference=ref,x=(top[0]-p[hi][0])*U,y=(top[1]-p[hi][1])*U)
    N(nettop,f'{ref}.{hi}'); N(netbot,f'{ref}.{lo}')
    return ref,(top[0],round(top[1]-(p[hi][1]-p[lo][1]),3))
def hpart(sym,value,left,netleft,netright,fp=None,prefix=None,rot=90):
    """A two-pin part lying flat with one pin at `left`; returns (ref, right point)."""
    ref=newref(prefix or ('LED' if sym=='LED' else sym[0] if sym in FP else 'D'))
    p=place(sym,ref,0,0,rot,value,fp or FP.get(sym))
    lf=min(p,key=lambda k:p[k][0]); rt=max(p,key=lambda k:p[k][0])
    m.call('sch_update',reference=ref,x=(left[0]-p[lf][0])*U,y=(left[1]-p[lf][1])*U)
    N(netleft,f'{ref}.{lf}'); N(netright,f'{ref}.{rt}')
    return ref,(round(left[0]+(p[rt][0]-p[lf][0]),3),left[1])
def shunt(sym,value,top,net,fp=None):
    """Part from `top` down to a ground symbol."""
    ref,bot=vpart(sym,value,top,net,'GND',fp); gnd(bot); return ref
def stub(ref,pins,num,dx,net):
    p=pins[str(num)]
    if dx<0: dx=-(2+round(len(net)*0.55))
    e=(p[0]+dx,p[1]); seg(p,e); lab(e,net); N(net,f'{ref}.{num}')
def rail(y,xs):
    for a,b in zip(xs,xs[1:]): seg((a,y),(b,y))
def check():
    info=m.call('sch_info')
    got=[set(x for x in n['pins'] if not x.startswith('#')) for n in info['nets']]
    names=[n['name'] for n in info['nets']]
    bad=0
    for net,pins in want.items():
        hit=[i for i,g in enumerate(got) if g&pins]
        if len(hit)!=1 or got[hit[0]]!=pins:
            bad+=1; print('NET',net,'wanted',sorted(pins),'got',[(names[i],sorted(got[i])) for i in hit])
    pr=info.get('problems',[])
    from collections import Counter
    print('parts',len(info.get('parts',info.get('symbols',[]))),'nets',len(got),'wanted',len(want),'wrong',bad,Counter(p['type'] for p in pr))
    for p in pr:
        if p['type']!='unconnected_pin': print(' ',p)
    return bad
