# Adds the PS3 layer's own units (src/*.cpp) to units.json with the port units' flags.
import json,glob
u=json.load(open('units.json'))
u=[x for x in u if not x['rel'].startswith(('ps3src/','pik/'))]
base=[x for x in u if x['rel']=='platform/gx/src/gx_fifo.cpp'][0]
for f in sorted(glob.glob('/home/claude/ngage/ps3/src/*.cpp')):
    a=[t for t in base['args']]
    a=['-I/home/claude/ngage/ps3/src','-I/home/claude/ngage/ps3stage/platform/gx/src','-I/home/claude/ngage/ps3stage/platform','-I/home/claude/ngage/ps3stage/src','-I/home/claude/ngage/ps3stage/game/libs/dolphin/include','-I/home/claude/ngage/ps3stage/game/include','-I/home/claude/ngage/ps3stage/platform/mods/include','-I/home/claude/ngage/ps3stage/ext','-I/home/claude/ngage/ps3stage/src/port_include','-I/home/claude/ngage/ps3stage/sdk/include']+a
    a=['-I/home/claude/ngage/ps3/pik']+a
    if f.split('/')[-1].startswith('lv2_') or f.split('/')[-1]=='pik_start.cpp': a=['-O2','-w','-mcpu=cell','-mstrict-align','-I/home/claude/ps3/ps3dev/ppu/include','-I/home/claude/ngage/ps3/pik']
    u.append({'src':f,'rel':'ps3src/'+f.split('/')[-1],'cc':'ppu-g++','args':a,'game':False})
PIK='/home/claude/ngage/ps3/pik/'
pf=['-O2','-w','-mcpu=cell','-mstrict-align','-fno-exceptions','-fno-rtti','-std=gnu++14','-funsigned-char','-fno-math-errno','-msave-toc-indirect','-mno-pointers-to-nested-functions','-I/home/claude/ps3/ps3dev/ppu/include','-I'+PIK+'gen','-I'+PIK]
for f in sorted(glob.glob(PIK+'gpu/*.cpp')+glob.glob(PIK+'rsx/*.cpp')+glob.glob(PIK+'rsx/fpasm/*.cpp')+glob.glob(PIK+'backend/*.cpp')):
    u.append({'src':f,'rel':'pik/'+f[len(PIK):],'cc':'ppu-g++','args':pf,'game':False})
json.dump(u,open('units.json','w'),indent=0)
