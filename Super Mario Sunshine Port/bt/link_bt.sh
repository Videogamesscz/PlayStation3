#!/bin/sh
# The game's global operator new/delete renamed (as the PC port's CMake does), so only game code allocates from JKR heaps.
set -e
cd /home/claude/ngage/bt
mkdir -p objg
for f in obj/game_*.o; do b=objg/$(basename $f); if [ ! -e $b ] || [ $f -nt $b ]; then powerpc64-linux-gnu-objcopy --redefine-syms=game_new_syms.txt $f $b; fi; done
powerpc64-linux-gnu-g++ -static -o sms_bt objg/*.o $(ls obj/*.o | grep -v "obj/game_" | grep -v src_port_main) -lpthread -lm
