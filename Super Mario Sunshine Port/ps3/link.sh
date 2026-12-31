#!/bin/bash
# Links sms.elf from obj/ (all but the PC's src/port_main.cpp).
export PATH=/home/claude/ps3/ps3dev/bin:/home/claude/ps3/ps3dev/ppu/bin:$PATH PSL1GHT=/home/claude/ps3/ps3dev
cd /home/claude/ngage/ps3
# The game's global operator new/delete renamed, as the PC port's CMake does: only game code allocates from
# JKR heaps (libstdc++, the platform layer and the renderer used them too, and a freed stage heap took their
# memory with it).
mkdir -p objg
for f in obj/game_*.o; do b=objg/$(basename $f); if [ ! -e $b ] || [ $f -nt $b ]; then ppu-objcopy --redefine-syms=game_new_syms.txt $f $b || exit 1; fi; done
OBJS="objg/*.o $(ls obj/*.o | grep -v '^obj/game_' | grep -v '^obj/src_port_main.cpp.o$')"
ppu-g++ -o sms.elf $OBJS -L$PSL1GHT/ppu/lib -Wl,--start-group -lrsx -lgcm_sys -lio -laudio -lsysutil -lsysmodule -lsysfs -lrt -llv2 -lm -lstdc++ -Wl,--end-group "$@" 2>link.err
r=$?; grep -o "undefined reference to \`[^']*'" link.err | sort | uniq -c | sort -rn > undef.txt
echo "exit $r; $(wc -l < undef.txt) undefined symbols"; [ $r = 0 ] && ls -la sms.elf
