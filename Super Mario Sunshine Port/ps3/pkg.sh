#!/bin/bash
# sms.elf -> SunshinePS3.pkg (+ .gnpdrm.pkg for HEN), title SMSP00001.
set -e
export PATH=/home/claude/ps3/ps3dev/bin:/home/claude/ps3/ps3dev/ppu/bin:$PATH PS3DEV=/home/claude/ps3/ps3dev
cd /home/claude/ngage/ps3
CID=UP0001-SMSP00001_00-0000000000000000
rm -rf pkgroot && mkdir -p pkgroot/USRDIR out
ppu-strip sms.elf -o sms.strip.elf
sprxlinker sms.strip.elf
make_self_npdrm sms.strip.elf pkgroot/USRDIR/EBOOT.BIN $CID > /dev/null
cp ${ICON:-$PS3DEV/bin/ICON0.PNG} pkgroot/ICON0.PNG
sfo --title "Super Mario Sunshine PS3" --appid "SMSP00001" -f $PS3DEV/bin/sfo.xml pkgroot/PARAM.SFO
pkg --contentid $CID pkgroot/ out/SunshinePS3.pkg > /dev/null
cp out/SunshinePS3.pkg out/SunshinePS3.gnpdrm.pkg
package_finalize out/SunshinePS3.gnpdrm.pkg
ls -la out
