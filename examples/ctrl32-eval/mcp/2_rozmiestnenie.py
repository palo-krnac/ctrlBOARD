from mcp import M
m=M()
m.call('board_open',path='s3_sch.ctrlboard')
P={'J3':(3.81,3.81,90,'back'),'J4':(3.81,21.55,90,'back'),'J1':(3.5,11.41,270,'front'),'U3':(11.6,7.3,0,'front'),'L1':(11.9,13.6,90,'front'),
'U2':(18.6,12.6,0,'front'),'Y2':(18.6,6.6,0,'front'),'U1':(27.6,10.6,180,'front'),'Y1':(26.2,16.4,0,'front'),'U4':(35.4,16.0,0,'front'),'U5':(35.4,12.4,0,'front'),
'U7':(22.9,16.6,0,'front'),'U8':(35.0,6.9,0,'front'),'U6':(30.6,16.6,0,'front'),'J5':(41.0,8.6,0,'front'),'J6':(40.9,14.6,90,'front'),'D1':(40.9,11.3,0,'front')}
for ref,(x,y,r,s) in P.items(): m.call('footprint_update',reference=ref,x=x,y=y,rotation=r,side=s)
c=m.call('collisions_check'); print(c['count'],[(k['first'],k['second']) for k in c['collisions']][:10])
a=m.call('airwires'); print({k:(v if not isinstance(v,list) else len(v)) for k,v in a.items()})
m.call('board_save',path='ctrl32-eval-s3.ctrlboard')
m.call('render_3d',path='ctrl32-eval-s3-top.png',yaw=0,pitch=90,width=1400,height=1100)
m.call('render_3d',path='ctrl32-eval-s3.png',yaw=-30,pitch=45,width=1400,height=900)
print(m.call('export_bom').__str__()[:300])
