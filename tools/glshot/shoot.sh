#!/bin/bash
# usage: shoot.sh names  -> builds, renders, converts to png, prints sheet path
set -e
cd /home/claude/fert
(cd /tmp/b && cmake --build . -j8 2>&1 | grep -E "error" || true)
g++ -std=c++20 -O2 -Itools/glshot/inc -Isrc tools/glshot/shot.cpp tools/glshot/shim.cpp src/render/gles/GLESRenderer.cpp /tmp/b/libgamedata.a /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -ldl -lpthread -o /tmp/shot 2>&1 | grep -E "error|undefined" || true
rm -f /tmp/shots/*.ppm
SHOTS="$1" timeout 280 /tmp/shot assets/runtime /tmp/shots ${2:-1280} ${3:-576} >/dev/null
python3 - "$1" <<'PY'
import sys,glob
from PIL import Image
names=[n for n in sys.argv[1].split(',')]
fs=[f for f in sorted(glob.glob('/tmp/shots/*.ppm'))]
ims=[Image.open(f) for f in fs]
for f,im in zip(fs,ims): im.save(f.replace('.ppm','.png'))
w,h=ims[0].size
cols=2 if len(ims)>1 else 1
rows=(len(ims)+cols-1)//cols
sc=1280/(w*cols)
sw,sh=int(w*sc),int(h*sc)
sheet=Image.new('RGB',(sw*cols,sh*rows))
for i,im in enumerate(ims): sheet.paste(im.resize((sw,sh)),((i%cols)*sw,(i//cols)*sh))
sheet.save('/tmp/shots/sheet.png')
PY
