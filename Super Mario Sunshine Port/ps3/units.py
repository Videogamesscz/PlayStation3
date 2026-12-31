# Builds units.json: the PS3 compile command of every unit (game + port + GX core), from the
# host compile_commands.json of the 360 tree, remapped to ps3stage/.
import json, os, shlex
X='/home/claude/ngage/xenon/'; SRC=X+'sms-xenon-source/'; HC=X+'hc64/'; ST='/home/claude/ngage/ps3stage/'
SHIM='/home/claude/ngage/ps3/ps3shim'
def listed(n): return [l.strip() for l in open(SRC+'xenon/'+n) if l.strip() and not l.startswith('#')]
port=set(listed('units-port.txt'))|set(listed('units-gx.txt'))
def remap(p):
    p=os.path.normpath(p)+('/' if p.endswith('/') else '')
    for a,b in ((HC+'patched/',ST+'game/'),(SRC+'decomp/',ST+'game/'),(HC+'ext-generated',ST+'ext-generated'),(SRC,ST)):
        if p.startswith(a): return b+p[len(a):]
    return p
out=[]
for e in json.load(open(HC+'compile_commands.json')):
    f=os.path.relpath(e['file'],SRC); c=e['command']
    if '_vkdeps' in f or '/vk/' in f or f.startswith('ext/multiplayer/'): continue
    game='-DVERSION_GMSE01' in c and ('-std=gnu++03' in c or '-std=gnu99' in c)
    rel=f
    for a,b in (('../hc64/patched/','game/'),('decomp/','game/')):
        if rel.startswith(a): rel=b+rel[len(a):]
    if not game and rel not in port: continue
    a=shlex.split(c); args=[]; i=1
    while i<len(a):
        t=a[i]
        if t in('-o','-MF','-MT','-MQ'): i+=2; continue
        if t=='-c': i+=2; continue
        if t in('-m64','-msse2','-mfpmath=sse','-fPIC','-g','-MD','-MMD','-Wall') or t.startswith('-Wno'): i+=1; continue
        if t=='-isystem' and 'SDL' in a[i+1]: i+=2; continue
        if t.startswith('-I'): t='-I'+remap(t[2:])
        elif t.startswith('/'): t=remap(t)
        elif t=='-include': args+=[t,remap(a[i+1])]; i+=2; continue
        args.append(t); i+=1
    args+=['-D_XBOX=1','-DSMS_PS3=1','-mcpu=cell','-fsigned-char','-mstrict-align']
    if not game: args=['-I'+SHIM+'/include','-I'+SHIM,'-include',SHIM+'/ps3_compat.h']+args
    cc='ppu-gcc' if (e['file'].endswith('.c') and '-x' not in a) else 'ppu-g++'
    out.append({'src':ST+rel,'rel':rel,'cc':cc,'args':args,'game':game})
json.dump(out,open('units.json','w'),indent=0)
print(len(out),'units;',sum(u['game'] for u in out),'game')
