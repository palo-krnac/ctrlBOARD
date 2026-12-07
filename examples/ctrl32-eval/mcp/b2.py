def block_usb(ox=0,oy=-30):
    o=lambda x,y:(ox+x,oy+y)
    G='GND'
    glevel(oy-15)
    j=place('USB_C_16','J1',ox+4,oy,value='USB-C')
    N('VBUS','J1.A4','J1.A9','J1.B4','J1.B9'); N(G,'J1.A1','J1.A12','J1.B1','J1.B12')
    N('USB_DP','J1.A6','J1.B6'); N('USB_DM','J1.A7','J1.B7'); N('CC1','J1.A5'); N('CC2','J1.B5'); N('USB_SHIELD','J1.S1')
    x=j['A4'][0]
    for n in ('A4','A9','B4','B9'): seg(j[n],(x+1,j[n][1]))
    ys=sorted([j[n][1] for n in ('A4','A9','B4','B9')],reverse=True)
    for a,b in zip(ys,ys[1:]): seg((x+1,a),(x+1,b))
    rail(ys[0],[x+1,x+34,x+39]); shunt('C','10uF 16V',(x+34,ys[0]),'VBUS','C_0805'); lab((x+39,ys[0]),'VBUS')
    seg(j['A5'],(x+28,j['A5'][1])); shunt('R','5.1k',(x+28,j['A5'][1]),'CC1')
    seg(j['B5'],(x+22,j['B5'][1])); shunt('R','5.1k',(x+22,j['B5'][1]),'CC2')
    for a,b,net in (('A6','B6','USB_DP'),('A7','B7','USB_DM')):
        seg(j[a],(x+2,j[a][1])); seg(j[b],(x+2,j[b][1])); seg((x+2,j[a][1]),(x+2,j[b][1])); seg((x+2,j[a][1]),(x+5,j[a][1])); lab((x+5,j[a][1]),net)
    g=[j[n] for n in ('A1','A12','B1','B12')]
    for a,b in zip(g,g[1:]): seg(a,b)
    seg(g[0],(g[0][0],g[0][1]-1)); gnd((g[0][0],g[0][1]-1))
    s=j['S1']; path(s,(s[0],s[1]-3),(s[0]+5,s[1]-3)); shunt('R','1M',(s[0]+5,s[1]-3),'USB_SHIELD')
    seg((s[0]+5,s[1]-3),(s[0]+11,s[1]-3)); shunt('C','4.7nF 50V',(s[0]+11,s[1]-3),'USB_SHIELD')
    # ESD protection
    u=place('USBLC6-2SC6','U9',ox+70,oy+1,value='USBLC6-2SC6',manufacturer='STMicroelectronics',mpn='USBLC6-2SC6')
    N('USB_DP','U9.1','U9.6'); N('USB_DM','U9.3','U9.4'); N('VBUS','U9.5'); N(G,'U9.2')
    for a,b,net in (('1','6','USB_DP'),('3','4','USB_DM')):
        xx=u[a][0]
        seg(u[a],(xx-1,u[a][1])); seg(u[b],(xx-1,u[b][1])); seg((xx-1,u[a][1]),(xx-1,u[b][1]))
        y=u[a][1] if net=='USB_DP' else u[b][1]
        seg((xx-1,y),(xx-3,y)); lab((xx-3,y),net)
    seg(u['5'],(u['5'][0],u['5'][1]+1)); lab((u['5'][0],u['5'][1]+1),'VBUS'); gnd(u['2'])
