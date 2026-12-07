exec(open('draw.py').read())
import glob
for f in sorted(glob.glob('b[0-9]*.py')): exec(open(f).read())
block_power(0,0)
for name in ['block_usb','block_mcu','block_eth','block_can','block_rs485','block_i2c','block_headers']:
    if name in globals(): globals()[name]()
bad=check()
m.call('render_schematic_svg',path='s3_draw.svg')
m.call('board_save',path='s3_draw.ctrlboard')

if bad: raise SystemExit('schematic nets are wrong')
r=m.call('sch_to_board'); print({k:(v if not isinstance(v,list) else len(v)) for k,v in r.items()}, r.get('missing_footprints'), r.get('unknown_pins'))
FIX={'J3':(3.81,3.81,90,'back'),'J4':(3.81,21.55,90,'back'),'J1':(3.5,11.41,270,'front'),'U3':(11.6,7.3,0,'front'),'L1':(11.9,13.6,90,'front'),
'U2':(18.6,12.6,0,'front'),'Y2':(18.6,6.6,0,'front'),'U1':(27.6,10.6,180,'front'),'Y1':(26.2,16.4,0,'front'),'U4':(35.4,16.0,0,'front'),'U5':(35.4,12.4,0,'front'),
'U7':(22.4,16.65,0,'front'),'U8':(35.0,6.9,0,'front'),'U6':(30.6,16.6,0,'front'),'J5':(41.3,7.1,0,'front'),'J6':(40.8,14.3,90,'front')}
for ref,(x,y,rr,sd) in FIX.items(): m.call('footprint_update',reference=ref,x=x,y=y,rotation=rr,side=sd)
m.call('footprint_update',reference='J6',model='' + os.environ.get('CTRL_LIBRARY','KiCad-Library') + '/fab_3D/Mech/BM04B-SRSS-TB -LF--SN---3DModel-STEP-56544.STEP',model_offset=[0,-1.8,0])
m.call('rules_set',clearance=0.1,track_width=0.127,via_diameter=0.4,via_drill=0.2,edge_clearance=0.2)
nomodel={}
for f in m.call('footprint_list')['footprints']:
    if not f.get('model'): nomodel.setdefault(f['footprint'],[]).append(f['reference'])
print('without 3D model:',nomodel)
m.call('board_save',path='ctrl32-eval-s3.ctrlboard')
m.call('render_schematic_svg',path='s3_draw.svg')
m.call('render_3d',path='s3f_top.png',yaw=0,pitch=90,width=1400,height=1100)
m.call('render_3d',path='s3f_iso.png',yaw=-30,pitch=45,width=1400,height=900)
b=m.call('export_bom'); open('s3_bom.csv','w').write(b['csv'])
