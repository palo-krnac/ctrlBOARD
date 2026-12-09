from pintypes import pin_type
from mcp import M
import json,os,sys
m=M()
K='' + os.environ.get('KICAD_3D','kicad-packages3D') + ''
m.call('board_new',name=globals().get('BOARD_NAME','ctrl32 eval S3'),width=43.18,height=22.82,layers=4)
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
for lib,nm in (('Package_TO_SOT_SMD','SOT-23-8'),('Package_SO','VSSOP-8_3.0x3.0mm_P0.65mm'),('Package_DFN_QFN','DFN-8-1EP_3x2mm_P0.5mm_EP1.3x1.5mm'),('Button_Switch_SMD','SW_SPST_B3U-1000P'),('Jumper','SolderJumper-2_P1.3mm_Open_Pad1.0x1.5mm')):
    m.call('library_import_kicad',path=os.environ.get('KICAD_FOOTPRINTS','kicad-footprints') + f'/{lib}.pretty/{nm}.kicad_mod',models=K)
rv=[dict(name=str(i+1),x=-1.35+0.9*i,y=-0.6,width=0.5,height=0.8) for i in range(4)]+[dict(name=str(5+i),x=1.35-0.9*i,y=0.6,width=0.5,height=0.8) for i in range(4)]
m.call('footprint_define',name='RV-3028-C7_3.2x1.5mm',pads=rv,graphics=[dict(layer='F.Fab',polygon=[[-1.6,-0.75],[1.6,-0.75],[1.6,0.75],[-1.6,0.75]],width=0.1),dict(layer='F.CrtYd',polygon=[[-1.95,-1.25],[1.95,-1.25],[1.95,1.25],[-1.95,1.25]],width=0.05),dict(layer='F.SilkS',line=[-1.95,-1.3,-1.95,-0.3],width=0.12),dict(layer='F.SilkS',text='${REFERENCE}',at=[0,2.0],size=0.8),dict(layer='F.Fab',text='${VALUE}',at=[0,-2.0],size=0.6)],model=K+'/Crystal.3dshapes/Crystal_SMD_MicroCrystal_CC7V-T1A-2Pin_3.2x1.5mm.step',fields={'manufacturer':'Micro Crystal','mpn':'RV-3028-C7'})
# ---- symbols ----------------------------------------------------------
def S(name,fp,pins,prefix='U'):
    m.call('symbol_define',name=name,prefix=prefix,footprint=fp,
           pins=[dict(number=str(n),name=nm,side=sd,type=pin_type(name,nm,prefix)) for n,nm,sd in pins])
S('CH390H','QFN-32-1EP_5x5mm_P0.5mm_EP3.6x3.6mm',[(17,'SCS','left'),(18,'SCK','left'),(19,'SDI','left'),(20,'SDO','left'),(24,'INT','left'),(27,'RSTB','left'),(30,'XI','left'),(31,'XO','left'),
 (10,'GPIO1','left'),(23,'GPIO2','left'),(28,'GPIO3','left'),(11,'EEDIO','left'),(12,'EECK','left'),(13,'EECS','left'),(14,'WOL','left'),
 (6,'MDITP','right'),(7,'MDITN','right'),(3,'MDIRP','right'),(4,'MDIRN','right'),(25,'LED2ACT','right'),(26,'LED1SPD','right'),(1,'VDDK','right'),(2,'RSVD','right'),(8,'NC','right'),(9,'NC','right'),(16,'NC','right'),(22,'NC','right'),
 (29,'AVDD33','top'),(15,'AVDD33','top'),(21,'VDDIO','top'),(5,'GND','bottom'),(32,'GND','bottom'),(33,'GND','bottom')])
S('LMR51610','SOT-23-6',[(5,'VIN','left'),(4,'EN','left'),(2,'GND','bottom'),(1,'CB','right'),(6,'SW','right'),(3,'FB','right')])
S('TCAN3414','SOT-23-8',[(1,'TXD','left'),(4,'RXD','left'),(8,'STB','left'),(5,'SHDN','left'),(3,'VCC','top'),(2,'GND','bottom'),(7,'CANH','right'),(6,'CANL','right')])
S('THVD2410','VSSOP-8_3.0x3.0mm_P0.65mm',[(4,'D','left'),(1,'R','left'),(3,'DE','left'),(2,'~RE','left'),(8,'VCC','top'),(5,'GND','bottom'),(6,'A','right'),(7,'B','right')])
S('MB85RC64TA','DFN-8-1EP_3x2mm_P0.5mm_EP1.3x1.5mm',[(5,'SDA','left'),(6,'SCL','left'),(7,'WP','left'),(1,'A0','right'),(2,'A1','right'),(3,'A2','right'),(8,'VDD','top'),(4,'VSS','bottom')])
S('RV-3028-C7','RV-3028-C7_3.2x1.5mm',[(4,'SDA','left'),(3,'SCL','left'),(2,'INT','left'),(8,'EVI','left'),(1,'CLKOUT','right'),(6,'VBACKUP','right'),(7,'VDD','top'),(5,'VSS','bottom')])
S('ADS1115','VSSOP-10_3x3mm',[(9,'SDA','left'),(10,'SCL','left'),(1,'ADDR','left'),(2,'ALERT','left'),(4,'AIN0','right'),(5,'AIN1','right'),(6,'AIN2','right'),(7,'AIN3','right'),(8,'VDD','top'),(3,'GND','bottom')])
S('USB_C_16','TYPE-C16PIN',[('A4','VBUS','right'),('A9','VBUS','right'),('B4','VBUS','right'),('B9','VBUS','right'),('A5','CC1','right'),('B5','CC2','right'),('A6','D+','right'),('B6','D+','right'),('A7','D-','right'),('B7','D-','right'),('A8','SBU1','right'),('B8','SBU2','right'),('A1','GND','bottom'),('A12','GND','bottom'),('B1','GND','bottom'),('B12','GND','bottom'),('S1','SHIELD','bottom')],'J')
S('UFL','U.FL_Hirose_U.FL-R-SMT-1_Vertical',[(1,'RF','left'),(2,'GND','bottom')],'J')
S('QWIIC','JST_SH_BM04B-SRSS-TB_1x04-1MP_P1.00mm_Vertical',[(1,'GND','left'),(2,'3V3','left'),(3,'SDA','left'),(4,'SCL','left'),('MP','MP','bottom')],'J')
S('SW_PUSH','SW_SPST_B3U-1000P',[(1,'1','left'),(2,'2','right')],'SW')
S('JP2','SolderJumper-2_P1.3mm_Open_Pad1.0x1.5mm',[(1,'1','left'),(2,'2','right')],'JP')
S('USBLC6-2SC6','SOT-23-6',[(1,'IO1','left'),(6,'IO1','left'),(3,'IO2','left'),(4,'IO2','left'),(5,'VBUS','top'),(2,'GND','bottom')])
