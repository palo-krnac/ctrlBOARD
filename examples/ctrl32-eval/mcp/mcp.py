import json, os, subprocess, sys
class M:
    def __init__(s):
        s.p=subprocess.Popen([os.environ.get('CTRLBOARD_CLI','ctrlboard-cli'),'mcp'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True)
        s.i=0
        s.rpc('initialize',{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'x','version':'1'}})
    def rpc(s,m,p):
        s.i+=1
        s.p.stdin.write(json.dumps({'jsonrpc':'2.0','id':s.i,'method':m,'params':p})+'\n'); s.p.stdin.flush()
        while True:
            r=json.loads(s.p.stdout.readline())
            if r.get('id')==s.i: return r
    def call(s,tool,**a):
        name=tool
        r=s.rpc('tools/call',{'name':name,'arguments':a})
        if 'error' in r: raise SystemExit(f'{name}: {r["error"]}')
        c=r['result']
        t=[x['text'] for x in c['content'] if x['type']=='text']
        if c.get('isError'): raise SystemExit(f'{name} {a}: {t}')
        try: return json.loads(t[0])
        except Exception: return t
