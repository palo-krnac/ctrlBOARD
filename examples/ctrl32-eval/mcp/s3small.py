"""Swaps seven parts of the S3 board for smaller packages, so that everything fits on the top side.
The folder SMALL_PARTS holds the footprints (.kicad_mod) and their STEP models side by side:
SOT-666, D_SOD-323F (KiCad), Crystal_SMD_2016-4Pin_2.0x1.6mm (KiCad-Library),
Texas_DRL0008A_SOT-583-8 (KiCad, by way of ariel-os/hophop-open-hardware) and
X2QFN-10_1.5x2mm_P0.5mm_TI_RUG0010A (modue/pcb-kicad-library)."""
import os, sys, glob
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from mcp import M
m = M(); X = os.environ.get('SMALL_PARTS', 'small-parts')
BOARD = os.path.join(HERE, '..', 'ctrl32-eval-s3.ctrlboard')
m.call('board_open', path=BOARD)
for f in sorted(glob.glob(X+'/*.kicad_mod')):
    print(f.split('/')[-1], m.call('library_import_kicad',path=f,models=X))
SW={
 'U9':('SOT-666','USBLC6-2P6',{'manufacturer':'STMicroelectronics','mpn':'USBLC6-2P6','supplier_pn':'C15999'}),
 'D2':('D_SOD-323F','PMEG6010CEJ 60V 1A',{'manufacturer':'Nexperia','mpn':'PMEG6010CEJ','supplier_pn':'C406049'}),
 'D3':('D_SOD-323F','PMEG6010CEJ 60V 1A',{'manufacturer':'Nexperia','mpn':'PMEG6010CEJ','supplier_pn':'C406049'}),
 'Y1':('Crystal_SMD_2016-4Pin_2.0x1.6mm','40MHz 10pF',{'manufacturer':'Murata','mpn':'XRCGB40M000F4M02R0','supplier_pn':'C1669679','description':'40MHz 10pF SMD2016-4P','Typ výrobcu':'','Výrobca':'','datasheet':''}),
 'Y2':('Crystal_SMD_2016-4Pin_2.0x1.6mm','25MHz 12pF',{'manufacturer':'Yajingxin','mpn':'T201625MLBDE2X','supplier_pn':'C20885028','description':'25MHz SMD2016-4P','Type':'','datasheet':''}),
 'U5':('Texas_DRL0008A_SOT-583-8','THVD1420',{'manufacturer':'Texas Instruments','mpn':'THVD1420DRLR','supplier_pn':'C3235555'}),
 'U8':('X2QFN-10_1.5x2mm_P0.5mm_TI_RUG0010A','ADS1115',{'manufacturer':'Texas Instruments','mpn':'ADS1115IRUGR'}),
}
for ref,(fp,val,fields) in SW.items():
    m.call('sch_update',reference=ref,footprint=fp,value=val,fields=fields)
    m.call('footprint_remove',reference=ref)
r=m.call('sch_to_board'); print({k:(v if not isinstance(v,list) else v[:10]) for k,v in r.items()})
for f in m.call('footprint_list')['footprints']:
    if f['reference'] in SW: print(f['reference'],f['footprint'],f['at'],[(p['name'],p['at'],p['net']) for p in f['pads']][:10],f.get('model',{}).get('size'))
m.call('board_save', path=BOARD)
