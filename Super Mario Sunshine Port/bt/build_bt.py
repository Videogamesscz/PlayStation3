import json,subprocess,os,sys,concurrent.futures as cf
u=json.load(open('/home/claude/ngage/ps3/units.json'))
out='/home/claude/ngage/bt/obj'; os.makedirs(out,exist_ok=True)
jobs=[]
for e in u:
    if e['rel'].startswith(('ps3src/','pik/')): continue
    a=[]; skip=0
    args=e['args']
    i=0
    while i<len(args):
        x=args[i]
        if x in('-include',) and 'ps3_compat' in args[i+1]: i+=2; continue
        if x.startswith('-I') and 'ps3shim' in x: i+=1; continue
        if x=='-mcpu=cell': a.append('-mcpu=970'); i+=1; continue
        a.append(x); i+=1
    if not e['game']: a=['-I/home/claude/ngage/bt/inc','-include','/home/claude/ngage/bt/inc/bt_compat.h']+a
    a=a+['-DBT_DEBUG=1']
    o=out+'/'+e['rel'].replace('/','_')+'.o'
    jobs.append((e['src'],a,o))
PS3S='/home/claude/ngage/ps3/src/'; PIK='/home/claude/ngage/ps3/pik/'
base=None
for e in u:
    if e['rel']=='ps3src/ps3_platform.cpp': base=e['args']
ba=[]; i=0
while i<len(base):
    x=base[i]
    if x=='-include' and 'ps3_compat' in base[i+1]: i+=2; continue
    if x.startswith('-I') and ('ps3shim' in x or 'ps3dev' in x): i+=1; continue
    if x=='-mcpu=cell': ba.append('-mcpu=970'); i+=1; continue
    ba.append(x); i+=1
ba=['-I/home/claude/ngage/bt/inc','-include','/home/claude/ngage/bt/inc/bt_compat.h','-I'+PIK,'-I'+PIK+'gen','-I'+PS3S]+ba
import glob
for f in [PS3S+n for n in ['ps3_stubs.cpp','ps3_gx_null.cpp','ps3_platform.cpp','ps3_fiber.cpp','ps3_gx_pik.cpp']]+glob.glob(PIK+'gpu/*.cpp')+glob.glob('/home/claude/ngage/bt/src/*.cpp'):
    jobs.append((f,ba+(['-std=gnu++14','-funsigned-char'] if '/pik/' in f else []),out+'/x_'+f.replace('/','_')+'.o'))
def run(j):
    s,a,o=j
    if os.path.exists(o) and os.path.getmtime(o)>os.path.getmtime(s) and not os.environ.get('FORCE'): return (s,0,'')
    cc='powerpc64-linux-gnu-gcc' if (s.endswith('.c') and '-x' not in a) else 'powerpc64-linux-gnu-g++'
    r=subprocess.run([cc,'-c','-g1']+a+[s,'-o',o],capture_output=True,text=True)
    return (s,r.returncode,r.stderr[-1500:])
bad=0
with cf.ThreadPoolExecutor(os.cpu_count()) as ex:
    for s,rc,err in ex.map(run,jobs):
        if rc: bad+=1; print('FAIL',s); print(err)
print(len(jobs),'units',bad,'failed')
