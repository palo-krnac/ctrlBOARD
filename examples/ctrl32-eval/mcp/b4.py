def block_eth(cx=222,cy=-8):
    G='GND'; V='+3V3'
    p=place('CH390H','U2',cx,cy,value='CH390H',manufacturer='WCH',mpn='CH390H',supplier='LCSC',supplier_pn='C7498452')
    o=lambda x,y:(cx+x,cy+y)
    glevel(cy-11)
    for n,net in {17:'ETH_CS',18:'ETH_SCK',19:'ETH_MOSI',20:'ETH_MISO',24:'ETH_INT',27:'RESET'}.items(): stub('U2',p,n,-2,net)
    for n,net in {6:'ETH_TX_P',7:'ETH_TX_N',3:'ETH_RX_P',4:'ETH_RX_N',25:'LED_ACT'}.items(): stub('U2',p,n,2,net)
    # crystal
    xi,xo=p['30'],p['31']
    N('ETH_XI','U2.30'); N('ETH_XO','U2.31')
    y=place('Q25Mhz','Y2',xi[0]-10.5,xo[1]-5,value='25MHz 12pF')
    a,b=y['1'],y['3']
    path(xi,(a[0],xi[1]),a); path(xo,(b[0],xo[1]),b)
    N('ETH_XI','Y2.1'); N('ETH_XO','Y2.3'); N(G,'Y2.2','Y2.4'); gnd(y['2'])
    seg(a,(a[0]-5,a[1])); shunt('C','NC',(a[0]-5,a[1]),'ETH_XI')
    seg(b,(b[0]+4,b[1])); shunt('C','NC',(b[0]+4,b[1]),'ETH_XO')
    # core supply
    N('ETH_VDDK','U2.1','U2.2'); k,r=p['1'],p['2']
    seg(k,(k[0]+2,k[1])); seg(r,(r[0]+2,r[1])); seg((k[0]+2,k[1]),(r[0]+2,r[1])); seg((r[0]+2,r[1]),(r[0]+6,r[1])); shunt('C','1uF',(r[0]+6,r[1]),'ETH_VDDK')
    # 3.3 V
    glevel(None)
    N(V,'U2.29','U2.15','U2.21'); ya=cy+13
    xs=sorted(p[n][0] for n in ('29','15','21'))
    for x in xs: seg((x,p['29'][1]),(x,ya))
    rail(ya,xs+[cx+12,cx+18,cx+24,cx+30,cx+35])
    for i,v in enumerate(['10uF','100nF','100nF','100nF']): shunt('C',v,(cx+12+6*i,ya),V)
    pwr((cx+35,ya))
    glevel(cy-11)
    N(G,'U2.5','U2.32','U2.33'); g=sorted(p[n] for n in ('5','32','33'))
    seg(g[0],g[1]); seg(g[1],g[2]); seg(g[1],(g[1][0],g[1][1]-1)); gnd((g[1][0],g[1][1]-1))

def bus_end(cx,cy,ref,p,pa,pb,neta,netb,term,esd_ref,esd_sym,esd_val,jp_ref,jp_val,rvals):
    """Protection diode and switchable termination on a two-wire bus leaving a transceiver."""
    G='GND'
    a,b=p[pa],p[pb]                       # a is the upper line
    e=place(esd_sym,esd_ref,a[0]+6,a[1]-7,value=esd_val)
    k1,k2=e['1'],e['2']; N(neta,f'{esd_ref}.1'); N(netb,f'{esd_ref}.2'); N(G,f'{esd_ref}.3'); gnd(e['3'])
    xe=a[0]+22
    rail(a[1],[a[0],k1[0],a[0]+14,xe]); seg((k1[0],a[1]),k1); lab((a[0]+14,a[1]),neta)
    seg(b,(k2[0],b[1])); seg((k2[0],b[1]),k2)
    yb=a[1]-6-3*len(rvals)
    path((k2[0],b[1]),(a[0]+10,b[1]),(a[0]+10,yb+3 if False else b[1]-5)); 
    lab((a[0]+10,b[1]-5),netb); path((a[0]+10,b[1]-5),(a[0]+10,yb),(xe,yb))
    j=place('JP2',jp_ref,xe,a[1]-3,rot=90,value=jp_val)
    top=max(j,key=lambda k:j[k][1]); bot=min(j,key=lambda k:j[k][1]); assert j[top]==(xe,a[1]),j
    N(neta,f'{jp_ref}.{top}'); N(term[0],f'{jp_ref}.{bot}')
    pt=j[bot]; nets=term+[netb]
    for i,v in enumerate(rvals):
        _,pt=vpart('R',v,pt,nets[i],nets[i+1])
    assert pt==(xe,yb),(pt,yb)
    return xe

def block_can(cx=10,cy=-66):
    G='GND'; V='+3V3'
    p=place('TCAN3414','U4',cx,cy,value='TCAN3414',manufacturer='Texas Instruments',mpn='TCAN3414DDFR')
    glevel(cy-13)
    stub('U4',p,1,-2,'CAN_TX'); stub('U4',p,4,-2,'CAN_RX')
    N(G,'U4.8','U4.5','U4.2'); s,h=p['8'],p['5']
    seg(s,(s[0]-2,s[1])); seg(h,(h[0]-2,h[1])); seg((s[0]-2,s[1]),(h[0]-2,h[1])); seg((h[0]-2,h[1]),(h[0]-2,h[1]-2)); gnd((h[0]-2,h[1]-2)); gnd(p['2'])
    glevel(None)
    N(V,'U4.3'); v=p['3']; seg(v,(v[0],v[1]+2)); pwr((v[0],v[1]+2)); rail(v[1]+2,[v[0],v[0]+5,v[0]+11])
    shunt('C','100nF',(v[0]+5,v[1]+2),V); shunt('C','1uF',(v[0]+11,v[1]+2),V)
    glevel(cy-13)
    N('CANH','U4.7'); N('CANL','U4.6')
    xe=bus_end(cx,cy,'U4',p,'7','6','CANH','CANL',['CAN_T','CAN_SPLIT'],'D10','PESD1CAN','PESD1CAN','JP1','CAN 120R',['60.4R','60.4R'])
    ys=p['7'][1]-9; seg((xe,ys),(xe+5,ys)); shunt('C','4.7nF',(xe+5,ys),'CAN_SPLIT')

def block_rs485(cx=70,cy=-66):
    G='GND'; V='+3V3'
    p=place('THVD2410','U5',cx,cy,value='THVD2410',manufacturer='Texas Instruments',mpn='THVD2410DGKR')
    glevel(cy-13)
    stub('U5',p,4,-2,'RS485_TX'); stub('U5',p,1,-2,'RS485_RX')
    N('RS485_DE','U5.3','U5.2'); d,r=p['3'],p['2']
    seg(d,(d[0]-2,d[1])); seg(r,(r[0]-2,r[1])); seg((d[0]-2,d[1]),(r[0]-2,r[1])); lab((d[0]-2,d[1]),'RS485_DE')
    shunt('R','10k',(r[0]-2,r[1]),'RS485_DE')
    N(G,'U5.5'); gnd(p['5'])
    glevel(None)
    N(V,'U5.8'); v=p['8']; seg(v,(v[0],v[1]+2)); pwr((v[0],v[1]+2)); seg((v[0],v[1]+2),(v[0]+5,v[1]+2)); shunt('C','100nF',(v[0]+5,v[1]+2),V)
    glevel(cy-13)
    N('RS485_A','U5.6'); N('RS485_B','U5.7')
    bus_end(cx,cy,'U5',p,'6','7','RS485_A','RS485_B',['RS485_T'],'D11','PSM712-LF-T7','SM712','JP2','RS485 120R',['120R'])
    # pull-up of the receiver output
    x,y=cx-16,cy+6
    pwr((x,y)); _,b=vpart('R','10k',(x,y),V,'RS485_RX'); lab(b,'RS485_RX')
