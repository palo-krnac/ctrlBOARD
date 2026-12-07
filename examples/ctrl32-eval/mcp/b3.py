GP={0:5,1:6,2:7,3:8,4:9,5:10,6:11,7:12,8:13,9:14,10:15,11:16,12:17,13:18,14:19,15:21,16:22,17:23,18:24,19:25,20:26,21:27,33:38,34:39,35:40,36:41,37:42,38:43,39:44,40:45,41:47,42:48,43:49,44:50,45:51,46:52,47:37,48:36}
def block_mcu(cx=140,cy=-25):
    G='GND'; V='+3V3'
    p=place('ESP32-S3','U1',cx,cy,value='ESP32-S3FH4R2',manufacturer='Espressif',mpn='ESP32-S3FH4R2',supplier='LCSC',supplier_pn='C3013940')
    o=lambda x,y:(cx+x,cy+y)
    left={15:'IO15',16:'IO16',39:'IO39',40:'IO40',41:'SDA',42:'SCL',33:'ETH_INT',34:'ETH_CS',35:'ETH_MOSI',36:'ETH_SCK',37:'ETH_MISO'}
    right={44:'IO44',20:'USB_DP',19:'USB_DM',0:'BOOT',17:'RS485_TX',18:'RS485_RX',21:'RS485_DE',45:'IO45',46:'IO46',47:'CAN_TX',48:'CAN_RX'}
    for g in (1,2,3,4,5,6,7,8,9,10,11,12,13,14): right[g]=f'IO{g}'
    for g,net in left.items(): stub('U1',p,GP[g],-2,net)
    for g,net in right.items(): stub('U1',p,GP[g],2,net)
    glevel(None); stub('U1',p,4,-2,'RESET'); gnd(p['57']); N(G,'U1.57')
    glevel(cy+17)
    # supply pins
    N(V,'U1.20','U1.46','U1.55','U1.56'); N('VDD3P3_RF','U1.2','U1.3'); N('VDD_SPI','U1.29')
    ya=cy+22
    xs=sorted({p[n][0] for n in ('20','46','55','56')})
    for x in xs: seg((x,p['20'][1]),(x,ya))
    rail(ya,xs+[cx+17,cx+23,cx+29,cx+35,cx+41,cx+46])
    for i,v in enumerate(['100nF','100nF','100nF','1uF','10uF']): shunt('C',v,(cx+17+6*i,ya),V)
    pwr((cx+46,ya))
    yb=cy+26; x2=p['2'][0]
    seg(p['2'],(x2,yb)); rail(yb,[x2,cx-8,cx-14,cx-17])
    shunt('C','100nF',(cx-8,yb),'VDD3P3_RF'); shunt('C','1uF',(cx-14,yb),'VDD3P3_RF')
    _,r=hpart('L','2.0nH',(cx-20,yb),V,'VDD3P3_RF'); assert r==(cx-17,yb),r
    pwr((cx-20,yb))
    yc=cy+30; x29=p['29'][0]
    path(p['29'],(x29,yc),(cx-44,yc)); shunt('C','1uF',(cx-44,yc),'VDD_SPI')
    # antenna
    N('RF_CHIP','U1.1')
    path(p['1'],o(-15,14),o(-15,20),o(-19,20)); shunt('C','NC (pF)',o(-19,20),'RF_CHIP')
    seg(o(-19,20),o(-22,20)); _,r=hpart('L','0R (nH)',o(-25,20),'RF_ANT','RF_CHIP'); assert r==o(-22,20)
    seg(o(-25,20),o(-28,20)); shunt('C','NC (pF)',o(-28,20),'RF_ANT'); seg(o(-28,20),o(-32,20))
    j=place('UFL','J5',cx-36,cy+20,value='U.FL',mirror=True); assert j['1']==o(-32,20),j
    N('RF_ANT','J5.1'); N(G,'J5.2'); gnd(j['2'])
    # crystal
    glevel(cy+2)
    N('XTAL_P_CHIP','U1.54'); N('XTAL_N','U1.53')
    seg(p['54'],o(-23,5)); _,r=hpart('L','24nH',o(-26,5),'XTAL_P','XTAL_P_CHIP'); assert r==o(-23,5)
    seg(o(-26,5),o(-29,5)); shunt('C','10pF',o(-29,5),'XTAL_P'); seg(o(-29,5),o(-33,5))
    y=place('Q40MHz','Y1',cx-33,cy+6.5,rot=270,value='40MHz 10pF')
    top=max(('1','3'),key=lambda k:y[k][1]); bot=min(('1','3'),key=lambda k:y[k][1])
    assert y[bot]==o(-33,5) and y[top]==o(-33,8),y
    N('XTAL_P',f'Y1.{bot}'); N('XTAL_N',f'Y1.{top}'); N(G,'Y1.2','Y1.4'); gnd(y['2'])
    path(p['53'],o(-24,6),o(-24,8),o(-33,8)); seg(o(-33,8),o(-38,8)); shunt('C','10pF',o(-38,8),'XTAL_N')
    # serial output and user LED
    glevel(None)
    N('U0TXD','U1.49'); seg(p['49'],o(15,14)); _,r=hpart('R','499R',o(15,14),'U0TXD','IO43'); seg(r,o(20,14)); lab(o(20,14),'IO43')
    N('LED_USER','U1.43'); q=p['43']; seg(q,(q[0]+2,q[1])); _,r=hpart('R','470R',(q[0]+2,q[1]),'LED_USER','LED_USER_A')
    seg(r,(r[0]+5,r[1])); _,k=hpart('LED','oranzova',(r[0]+5,r[1]),'LED_USER_A',G,rot=180); seg(k,(k[0]+3,k[1])); gnd((k[0]+3,k[1]))
    # reset and boot buttons
    bx,by=cx-30,cy-24
    glevel(by-3)
    lab((bx,by),'RESET'); rail(by,[bx,bx+4,bx+10,bx+14])
    vpart('R','10k',(bx+4,by+3),V,'RESET'); pwr((bx+4,by+3)); shunt('C','1uF',(bx+10,by),'RESET')
    s=place('SW_PUSH','SW1',bx+17,by,value='RESET'); assert s['1']==(bx+14,by),s
    N('RESET','SW1.1'); N(G,'SW1.2'); seg(s['2'],(bx+22,by)); gnd((bx+22,by))
    by-=10; glevel(by-3)
    lab((bx,by),'BOOT'); rail(by,[bx,bx+10,bx+14]); shunt('C','NC',(bx+10,by),'BOOT')
    s=place('SW_PUSH','SW2',bx+17,by,value='BOOT'); N('BOOT','SW2.1'); N(G,'SW2.2'); seg(s['2'],(bx+22,by)); gnd((bx+22,by))
