# Compiles units.json with ppu-g++ into obj/ (skips up-to-date objects). Usage: build.py [filter] [-j N]
import json, os, sys, subprocess, concurrent.futures as cf
os.environ['PATH']='/home/claude/ps3/ps3dev/bin:/home/claude/ps3/ps3dev/ppu/bin:'+os.environ['PATH']
flt=[a for a in sys.argv[1:] if not a.startswith('-')]
seen=set(); units=[]
for u in json.load(open('units.json')):
    if u['rel'] in seen: continue
    seen.add(u['rel']); units.append(u)
if flt: units=[u for u in units if any(f in u['rel'] for f in flt)]
os.makedirs('obj',exist_ok=True); os.makedirs('err',exist_ok=True)
def one(u):
    n=u['rel'].replace('/','_'); o='obj/'+n+'.o'
    if os.path.exists(o) and os.path.getmtime(o)>os.path.getmtime(u['src']) and not os.environ.get('FORCE'): return (u['rel'],True)
    r=subprocess.run([u['cc']]+u['args']+['-c',u['src'],'-o',o],capture_output=True,text=True)
    open('err/'+n+'.txt','w').write(r.stderr)
    if r.returncode and os.path.exists(o): os.remove(o)
    return (u['rel'],r.returncode==0)
bad=[]
with cf.ThreadPoolExecutor(int(os.environ.get('J','2'))) as ex:
    for i,(rel,ok) in enumerate(ex.map(one,units)):
        if not ok: bad.append(rel)
print(len(units)-len(bad),'ok',len(bad),'failed'); open('failed.txt','w').write('\n'.join(bad))
for b in bad[:40]: print('FAIL',b)
