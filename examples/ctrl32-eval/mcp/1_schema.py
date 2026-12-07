from mcp import M
import json,sys
m=M()
m.call('board_new',name='ctrl32 eval S3',width=43.18,height=22.82,layers=4)
# ---- footprints -------------------------------------------------------
def tworows(n,pitch,span,w,h):
    pads=[];half=n//2
    for i in range(half):
        y=(half-1)/2*pitch-i*pitch
        pads.append(dict(name=str(i+1),x=-span/2,y=y,width=w,height=h))
    for i in range(half):
        y=-(half-1)/2*pitch+i*pitch
        pads.append(dict(name=str(half+i+1),x=span/2,y=y,width=w,height=h))
    return pads
m.call('footprint_define',name='SOT-23-8_DDF',pads=tworows(8,0.65,2.6,1.05,0.45),fields={'note':'TI DDF, SOT-23-THIN 8'})
m.call('footprint_define',name='VSSOP-8_3x3mm_P0.65mm',pads=tworows(8,0.65,4.4,1.4,0.45))
m.call('footprint_define',name='SON-8_2x3mm_P0.5mm',pads=tworows(8,0.5,2.8,0.7,0.28))
rv=[dict(name=str(i+1),x=-1.35+0.9*i,y=-0.6,width=0.5,height=0.8) for i in range(4)]+[dict(name=str(5+i),x=1.35-0.9*i,y=0.6,width=0.5,height=0.8) for i in range(4)]
m.call('footprint_define',name='RV-3028-C7_3.2x1.5mm',pads=rv,fields={'manufacturer':'Micro Crystal','mpn':'RV-3028-C7'})
m.call('footprint_define',name='SW_SMD_2.6x1.6mm',pads=[dict(name='1',x=-1.2,y=0,width=0.7,height=1.0),dict(name='2',x=1.2,y=0,width=0.7,height=1.0)])
m.call('footprint_define',name='SolderJumper_2_Open',pads=[dict(name='1',x=-0.45,y=0,width=0.6,height=0.9),dict(name='2',x=0.45,y=0,width=0.6,height=0.9)])
# ---- symbols ----------------------------------------------------------
def S(name,fp,pins,prefix='U'):
    m.call('symbol_define',name=name,prefix=prefix,footprint=fp,pins=[dict(number=str(n),name=nm,side=sd) for n,nm,sd in pins])
S('CH390H','QFN-32-1EP_5x5mm_P0.5mm_EP3.6x3.6mm',[(17,'SCS','left'),(18,'SCK','left'),(19,'SDI','left'),(20,'SDO','left'),(24,'INT','left'),(27,'RSTB','left'),(30,'XI','left'),(31,'XO','left'),
 (10,'GPIO1','left'),(23,'GPIO2','left'),(28,'GPIO3','left'),(11,'EEDIO','left'),(12,'EECK','left'),(13,'EECS','left'),(14,'WOL','left'),
 (6,'MDITP','right'),(7,'MDITN','right'),(3,'MDIRP','right'),(4,'MDIRN','right'),(25,'LED2ACT','right'),(26,'LED1SPD','right'),(1,'VDDK','right'),(2,'RSVD','right'),(8,'NC','right'),(9,'NC','right'),(16,'NC','right'),(22,'NC','right'),
 (29,'AVDD33','top'),(15,'AVDD33','top'),(21,'VDDIO','top'),(5,'GND','bottom'),(32,'GND','bottom'),(33,'GND','bottom')])
S('LMR51610','SOT-23-6',[(5,'VIN','left'),(4,'EN','left'),(2,'GND','bottom'),(1,'CB','right'),(6,'SW','right'),(3,'FB','right')])
S('TCAN3414','SOT-23-8_DDF',[(1,'TXD','left'),(4,'RXD','left'),(8,'STB','left'),(5,'SHDN','left'),(3,'VCC','top'),(2,'GND','bottom'),(7,'CANH','right'),(6,'CANL','right')])
S('THVD2410','VSSOP-8_3x3mm_P0.65mm',[(4,'D','left'),(1,'R','left'),(3,'DE','left'),(2,'~RE','left'),(8,'VCC','top'),(5,'GND','bottom'),(6,'A','right'),(7,'B','right')])
S('MB85RC64TA','SON-8_2x3mm_P0.5mm',[(5,'SDA','left'),(6,'SCL','left'),(7,'WP','left'),(1,'A0','right'),(2,'A1','right'),(3,'A2','right'),(8,'VDD','top'),(4,'VSS','bottom')])
S('RV-3028-C7','RV-3028-C7_3.2x1.5mm',[(4,'SDA','left'),(3,'SCL','left'),(2,'INT','left'),(8,'EVI','left'),(1,'CLKOUT','right'),(6,'VBACKUP','right'),(7,'VDD','top'),(5,'VSS','bottom')])
S('ADS1115','VSSOP-10_3x3mm',[(9,'SDA','left'),(10,'SCL','left'),(1,'ADDR','left'),(2,'ALERT','left'),(4,'AIN0','right'),(5,'AIN1','right'),(6,'AIN2','right'),(7,'AIN3','right'),(8,'VDD','top'),(3,'GND','bottom')])
S('USB_C_16','TYPE-C16PIN',[('A4','VBUS','right'),('A9','VBUS','right'),('B4','VBUS','right'),('B9','VBUS','right'),('A5','CC1','right'),('B5','CC2','right'),('A6','D+','right'),('B6','D+','right'),('A7','D-','right'),('B7','D-','right'),('A8','SBU1','right'),('B8','SBU2','right'),('A1','GND','bottom'),('A12','GND','bottom'),('B1','GND','bottom'),('B12','GND','bottom'),('S1','SHIELD','bottom')],'J')
S('UFL','U.FL_Hirose_U.FL-R-SMT-1_Vertical',[(1,'RF','left'),(2,'GND','bottom')],'J')
S('QWIIC','JST_SH_BM04B-SRSS-TB_1x04-1MP_P1.00mm_Vertical',[(1,'GND','left'),(2,'3V3','left'),(3,'SDA','left'),(4,'SCL','left'),('MP','MP','bottom')],'J')
S('SW_PUSH','SW_SMD_2.6x1.6mm',[(1,'1','left'),(2,'2','right')],'SW')
S('JP2','SolderJumper_2_Open',[(1,'1','left'),(2,'2','right')],'JP')
# ---- parts ------------------------------------------------------------
nets={}
def N(net,*pins): nets.setdefault(net,[]).extend(pins)
pos=[0,0]
def place(sym,ref,value='',fp=None,big=False,**fields):
    a=dict(symbol=sym,x=pos[0],y=pos[1],reference=ref)
    if value: a['value']=value
    if fp: a['footprint']=fp
    if fields: a['fields']=fields
    m.call('sch_place',**a)
    pos[0]+= 70 if big else 25
    if pos[0]>420: pos[0]=0; pos[1]-= 90 if big else 40
def row(dy): pos[0]=0; pos[1]-=dy
LC='LCSC'
place('ESP32-S3','U1','ESP32-S3FH4R2',big=True,manufacturer='Espressif',mpn='ESP32-S3FH4R2',supplier=LC,supplier_pn='C3013940')
place('CH390H','U2','CH390H',big=True,manufacturer='WCH',mpn='CH390H',supplier=LC,supplier_pn='C7498452')
place('Conn_02x15','J3','J3',big=True); place('Conn_02x15','J4','J4',big=True)
place('USB_C_16','J1','USB-C',big=True)
row(90)
place('LMR51610','U3','LMR51610Y',big=True,manufacturer='Texas Instruments',mpn='LMR51610YDBVR')
place('TCAN3414','U4','TCAN3414',big=True,manufacturer='Texas Instruments',mpn='TCAN3414DDFR')
place('THVD2410','U5','THVD2410',big=True,manufacturer='Texas Instruments',mpn='THVD2410DGKR')
place('RV-3028-C7','U6','RV-3028-C7',big=True,manufacturer='Micro Crystal',mpn='RV-3028-C7 32.768kHz 1ppm TA QC',supplier=LC,supplier_pn='C3019759')
place('MB85RC64TA','U7','MB85RC64TA',big=True,manufacturer='Fujitsu / RAMXEED',mpn='MB85RC64TAPN-G-AMEWE1')
place('ADS1115','U8','ADS1115',big=True,manufacturer='Texas Instruments',mpn='ADS1115IDGSR')
row(60)
place('Q40MHz','Y1','40MHz'); place('Q25Mhz','Y2','25MHz 12pF'); place('WS2812B_2020','D1','WS2812B-2020')
place('UFL','J5','U.FL'); place('QWIIC','J6','Qwiic'); place('SW_PUSH','SW1','RESET'); place('SW_PUSH','SW2','BOOT')
place('JP2','JP1','CAN 120R'); place('JP2','JP2','RS485 120R')
place('L','L1','8.2uH',fp='L_Sunlord_MWSA0402S'); place('L','L2','0R/2.0nH',fp='L_0402')
place('D','D2','SS16 60V',fp='SOD-123'); place('D','D3','SS16 60V',fp='SOD-123')
row(60)
cn=[0]; rn=[0]
def C(value,a,b,fp='C_0402'):
    cn[0]+=1; ref=f'C{cn[0]}'; place('C',ref,value,fp=fp); N(a,ref+'.1'); N(b,ref+'.2')
def R(value,a,b):
    rn[0]+=1; ref=f'R{rn[0]}'; place('R',ref,value,fp='R_0402'); N(a,ref+'.1'); N(b,ref+'.2')
G='GND'; V='+3V3'
# ESP32-S3
gp={0:5,1:6,2:7,3:8,4:9,5:10,6:11,7:12,8:13,9:14,10:15,11:16,12:17,13:18,14:19,15:21,16:22,17:23,18:24,19:25,20:26,21:27,33:38,34:39,35:40,36:41,37:42,38:43,39:44,40:45,41:47,42:48,43:49,44:50,45:51,46:52,47:37,48:36}
def io(n): return f'U1.{gp[n]}'
N(V,'U1.2','U1.3','U1.20','U1.46','U1.55','U1.56'); N(G,'U1.57'); N('VDD_SPI','U1.29')
for v in ['10uF','100nF','100nF','100nF','100nF','1uF']: C(v,V,G)
C('1uF','VDD_SPI',G)
N('RESET','U1.4','SW1.1','U2.27','J4.26'); N(G,'SW1.2','SW2.2'); R('10k',V,'RESET'); C('1uF','RESET',G)
N('BOOT',io(0),'SW2.1')
N('XTAL_P','U1.54','Y1.1'); N('XTAL_N','U1.53','Y1.3'); N(G,'Y1.2','Y1.4'); C('10pF','XTAL_P',G); C('10pF','XTAL_N',G)
N('RF_CHIP','U1.1','L2.1'); N('RF_ANT','L2.2','J5.1'); N(G,'J5.2'); C('NC','RF_CHIP',G); C('NC','RF_ANT',G)
N('USB_DM',io(19),'J1.A7','J1.B7','J4.3'); N('USB_DP',io(20),'J1.A6','J1.B6','J4.1')
N('VBUS','J1.A4','J1.A9','J1.B4','J1.B9','J3.23','D3.2'); N(G,'J1.A1','J1.A12','J1.B1','J1.B12','J1.S1')
N('CC1','J1.A5'); N('CC2','J1.B5'); R('5.1k','CC1',G); R('5.1k','CC2',G)
# power
N('VIN','J3.29','D2.2'); N('VSYS','D2.1','D3.1','U3.5'); R('100k','VSYS','BUCK_EN'); N('BUCK_EN','U3.4')
C('2.2uF 100V','VSYS',G,'C_0805'); C('100nF 100V','VSYS',G,'C_0603')
N(G,'U3.2'); N('BUCK_SW','U3.6','L1.1'); N(V,'L1.2','J3.3'); C('100nF','BUCK_CB','BUCK_SW'); N('BUCK_CB','U3.1')
N('BUCK_FB','U3.3'); R('69.8k',V,'BUCK_FB'); R('22.1k','BUCK_FB',G); C('10uF 16V',V,G,'C_0805'); C('10uF 16V',V,G,'C_0805')
# Ethernet
N('ETH_CS',io(34),'U2.17'); N('ETH_SCK',io(36),'U2.18'); N('ETH_MOSI',io(35),'U2.19'); N('ETH_MISO',io(37),'U2.20'); N('ETH_INT',io(33),'U2.24')
N('ETH_XI','U2.30','Y2.1'); N('ETH_XO','U2.31','Y2.3'); N(G,'Y2.2','Y2.4','U2.5','U2.32','U2.33')
N(V,'U2.29','U2.15','U2.21'); N('ETH_VDDK','U2.1','U2.2'); C('1uF','ETH_VDDK',G); C('10uF',V,G); C('100nF',V,G); C('100nF',V,G); C('100nF',V,G)
N('ETH_TX_P','U2.6','J4.7'); N('ETH_TX_N','U2.7','J4.9'); N('ETH_RX_P','U2.3','J4.13'); N('ETH_RX_N','U2.4','J4.15'); N('LED_ACT','U2.25','J4.19')
# CAN
N('CAN_TX',io(47),'U4.1'); N('CAN_RX',io(48),'U4.4'); N(G,'U4.2','U4.8','U4.5'); N(V,'U4.3'); C('100nF',V,G)
N('CANH','U4.7','J4.23','JP1.1'); N('CANL','U4.6','J4.25'); R('120R','CAN_TERM','CANL'); N('CAN_TERM','JP1.2')
# RS-485
N('RS485_TX',io(17),'U5.4'); N('RS485_RX',io(18),'U5.1'); N('RS485_DE',io(21),'U5.3','U5.2'); N(G,'U5.5'); N(V,'U5.8'); C('100nF',V,G); R('10k','RS485_DE',G)
N('RS485_A','U5.6','J4.27','JP2.1'); N('RS485_B','U5.7','J4.29'); R('120R','RS485_TERM','RS485_B'); N('RS485_TERM','JP2.2')
# I2C
N('SDA',io(41),'U6.4','U7.5','U8.9','J6.3','J3.14'); N('SCL',io(42),'U6.3','U7.6','U8.10','J6.4','J3.16'); R('4.7k',V,'SDA'); R('4.7k',V,'SCL')
N(V,'U6.7','U7.8','U8.8','J6.2'); N(G,'U6.5','U6.8','U7.4','U7.7','U7.1','U7.2','U7.3','U8.3','U8.1','J6.1','J6.MP')
C('100nF',V,G); C('100nF',V,G); C('100nF',V,G)
N('VBAT','U6.6','J4.21'); C('100nF','VBAT',G)
for i,p in enumerate([7,9,11,13]): N(f'AIN{i}',f'U8.{4+i}',f'J3.{p}')
# RGB LED
N('RGB',io(38),'D1.3'); N(V,'D1.4'); N(G,'D1.2'); C('100nF',V,G)
# headers
for pin,g in {15:1,17:2,19:3,21:4,6:5,8:6,10:7,12:8,1:12}.items(): N(f'IO{g}',io(g),f'J3.{pin}')
for pin,g in {2:13,4:11,6:10,8:46,10:45,12:40,14:39,16:16,18:15,20:14,22:9,28:44,30:43}.items(): N(f'IO{g}',io(g),f'J4.{pin}')
N(G,'J3.27','J4.5','J4.11','J4.17','J4.24')
for net,pins in nets.items(): m.call('sch_connect',net=net,pins=pins)
info=m.call('sch_info')
pr=info.get('problems',[])
print('parts',len(info.get('parts',info.get('symbols',[]))),'nets',len(info.get('nets',[])),'problems',len(pr))
from collections import Counter
print(Counter(p.get('type') for p in pr))
for p in pr:
    if p.get('type')!='unconnected_pin' : print(p)
print([p['message'] for p in pr if p.get('type')=='unconnected_pin'][:60])
m.call('render_schematic_svg',path='s3_sch.svg')
r=m.call('sch_to_board'); print({k:(v if not isinstance(v,list) else len(v)) for k,v in r.items()}); print(r.get('missing_footprints'),r.get('unknown_pins'))
m.call('board_save',path='s3_sch.ctrlboard')
