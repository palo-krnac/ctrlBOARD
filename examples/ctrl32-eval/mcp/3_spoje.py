from mcp import M
import json,time,sys
m=M()
m.call('board_open',path='s3_placed.ctrlboard')
c=m.call('collisions_check'); print('collisions',[(k['first'],k['second']) for k in c['collisions']])
print(m.call('rules_set',clearance=0.1,track_width=0.127,via_diameter=0.4,via_drill=0.2,edge_clearance=0.2))
m.call('zone_add',net='GND',layer='In1.Cu'); m.call('zone_add',net='+3V3',layer='In2.Cu'); m.call('zone_add',net='GND',layer='B.Cu')
t=time.time()
r=m.call('autoroute',grid=float(sys.argv[1]) if len(sys.argv)>1 else 0.05)
print('time',round(time.time()-t),'s')
print({k:(v if not isinstance(v,(list,dict)) else len(v)) for k,v in r.items()})
bad=[n for n in r.get('nets',[]) if not n.get('routed',True)]
print('failed',len(bad)); 
for n in bad[:40]: print(' ',n.get('name'),'-',n.get('reason'))
d=m.call('drc_check'); v=d.get('violations',d)
from collections import Counter
print('drc',len(v),Counter(x['type'] for x in v))
m.call('board_save',path='s3_routed.ctrlboard')
m.call('render_svg',path='s3_routed.svg')
m.call('render_3d',path='s3r_top.png',yaw=0,pitch=90,width=1600,height=900)
for x in v:
    if x['type'] in ('short','clearance','hole_clearance','edge_clearance'): print(x['type'],x['at'],x['message'][:110])
