from mcp import M
m=M()
m.call('board_open',path='s3_sch.ctrlboard')
FIX={'J3':(3.81,3.81,90,'back'),'J4':(3.81,21.55,90,'back'),'J1':(3.5,11.41,270,'front'),'U3':(11.6,7.3,0,'front'),'L1':(11.9,13.6,90,'front'),
'U2':(18.6,12.6,0,'front'),'Y2':(18.6,6.6,0,'front'),'U1':(27.6,10.6,180,'front'),'Y1':(26.2,16.4,0,'front'),'U4':(35.4,16.0,0,'front'),'U5':(35.4,12.4,0,'front'),
'U7':(22.4,16.65,0,'front'),'U8':(35.0,6.9,0,'front'),'U6':(30.6,16.6,0,'front'),'J5':(41.3,7.1,0,'front'),'J6':(40.8,14.3,90,'front')}
for ref,(x,y,r,s) in FIX.items(): m.call('footprint_update',reference=ref,x=x,y=y,rotation=r,side=s)
m.call('rules_set',clearance=0.1,track_width=0.127,via_diameter=0.4,via_drill=0.2,edge_clearance=0.2)
m.call('board_save',path='ctrl32-eval-s3.ctrlboard')
m.call('render_3d',path='ctrl32-eval-s3-top.png',yaw=0,pitch=90,width=1400,height=1100)
m.call('render_3d',path='ctrl32-eval-s3.png',yaw=-30,pitch=45,width=1400,height=900)
