def block_i2c(cx=125,cy=-74):
    G='GND'; V='+3V3'
    def supply(ref,p,pin,cap=True,extra=None):
        glevel(cy+2)
        v=p[pin]; N(V,f'{ref}.{pin}'); seg(v,(v[0],v[1]+2)); pwr((v[0],v[1]+2))
        xs=[v[0],v[0]+5]+([v[0]+11] if extra else [])
        rail(v[1]+2,xs); shunt('C','100nF',(v[0]+5,v[1]+2),V)
        if extra: shunt('C',extra,(v[0]+11,v[1]+2),V)
        glevel(cy-6)
    def tie_gnd(ref,p,pins,side):
        pts=[p[n] for n in pins]; x=pts[0][0]+side*2
        for n,q in zip(pins,pts): seg(q,(x,q[1])); N(G,f'{ref}.{n}')
        ys=sorted(q[1] for q in pts)
        for a,b in zip(ys,ys[1:]): seg((x,a),(x,b))
        seg((x,ys[0]),(x,ys[0]-2)); gnd((x,ys[0]-2))
    # RTC
    glevel(cy-6)
    p=place('RV-3028-C7','U6',cx,cy,value='RV-3028-C7',manufacturer='Micro Crystal',mpn='RV-3028-C7 32.768kHz 1ppm TA QC',supplier='LCSC',supplier_pn='C3019759')
    stub('U6',p,4,-2,'SDA'); stub('U6',p,3,-2,'SCL'); tie_gnd('U6',p,['8'],-1); N(G,'U6.5'); gnd(p['5']); supply('U6',p,'7')
    N('VBACKUP','U6.6'); b=p['6']; rail(b[1],[b[0],b[0]+4,b[0]+7]); shunt('C','100nF',(b[0]+4,b[1]),'VBACKUP')
    _,r=hpart('R','1k',(b[0]+7,b[1]),'VBACKUP','VBAT'); seg(r,(r[0]+2,r[1])); lab((r[0]+2,r[1]),'VBAT')
    # FRAM
    x=cx+36
    p=place('MB85RC64TA','U7',x,cy,value='MB85RC64TA',manufacturer='RAMXEED',mpn='MB85RC64TAPN-G-AMEWE1')
    stub('U7',p,5,-2,'SDA'); stub('U7',p,6,-2,'SCL'); tie_gnd('U7',p,['7'],-1); tie_gnd('U7',p,['1','2','3'],1); N(G,'U7.4'); gnd(p['4']); supply('U7',p,'8')
    # ADC
    x=cx+68
    p=place('ADS1115','U8',x,cy,value='ADS1115',manufacturer='Texas Instruments',mpn='ADS1115IDGSR')
    stub('U8',p,9,-2,'SDA'); stub('U8',p,10,-2,'SCL'); tie_gnd('U8',p,['1'],-1); N(G,'U8.3'); gnd(p['3']); supply('U8',p,'8',extra='1uF')
    for i in range(4): stub('U8',p,4+i,2,f'ADC{i}')
    # Qwiic
    x=cx+104
    p=place('QWIIC','J6',x,cy,value='Qwiic')
    stub('J6',p,3,-2,'SDA'); stub('J6',p,4,-2,'SCL'); N(G,'J6.1','J6.MP'); N(V,'J6.2'); gnd(p['MP'])
    g=p['1']; seg(g,(g[0]-7,g[1])); gnd((g[0]-7,g[1]))
    v=p['2']; path(v,(v[0]-4,v[1]),(v[0]-4,v[1]+4)); pwr((v[0]-4,v[1]+4))
    # pull-ups and input filters
    y=cy-18; glevel(y-3)
    for i,net in enumerate(['SDA','SCL']):
        x=cx-4+8*i; pwr((x,y+3)); _,b=vpart('R','4.7k',(x,y+3),V,net); seg(b,(x,b[1]-1)); lab((x,b[1]-1),net)
    for i in range(4):
        x=cx+22+22*i
        lab((x,y),f'AIN{i}'); seg((x,y),(x+3,y)); _,r=hpart('R','100R',(x+3,y),f'AIN{i}',f'ADC{i}')
        rail(y,[r[0],r[0]+3,r[0]+6]); shunt('C','10nF',(r[0]+3,y),f'ADC{i}'); lab((r[0]+6,y),f'ADC{i}')

def block_headers(cx=215,cy=-44):
    glevel(None)
    G='GND'; V='+3V3'
    j3={1:'IO12',3:V,7:'AIN0',9:'AIN1',11:'AIN2',13:'AIN3',15:'IO1',17:'IO2',19:'IO3',21:'IO4',23:'VBUS',27:G,29:'VIN',
        6:'IO5',8:'IO6',10:'IO7',12:'IO8',14:'SDA',16:'SCL'}
    j4={1:'USB_DP',3:'USB_DM',5:G,7:'ETH_TX_P',9:'ETH_TX_N',11:G,13:'ETH_RX_P',15:'ETH_RX_N',17:G,19:'LED_ACT',21:'VBAT',23:'CANH',25:'CANL',27:'RS485_A',29:'RS485_B',
        2:'IO13',4:'IO11',6:'IO10',8:'IO46',10:'IO45',12:'IO40',14:'IO39',16:'IO16',18:'IO15',20:'IO14',22:'IO9',24:G,26:'RESET',28:'IO44',30:'IO43'}
    j3=globals().get('J3MAP',j3); j4=globals().get('J4MAP',j4)      # another board brings its own tables
    for ref,x,table in (('J3',cx,j3),('J4',cx+34,j4)):
        p=place('Conn_02x15',ref,x,cy,value=ref)
        for n,net in table.items(): stub(ref,p,n,-2 if n%2 else 2,net)
