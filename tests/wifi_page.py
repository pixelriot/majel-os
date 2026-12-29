"""WI-FI page: the scenarios of tests/wifi_page.h on the stage of tests/m11_flow.py.
Real service and renderer on ARM64 under QEMU. No device, no network.
Frames and screens.png land only under build/wifi-page/.
  python3 tests/wifi_page.py [scenario ...]
"""
import hashlib,struct,sys,time,zlib
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent))
import m11_flow
from m11_flow import ROOT
sys.path.insert(0,str(ROOT))
import lab,wifi_join

ALL=['states','unlock','auto','locked','open','loss','names','quiet','double','scan','scankey']
OUT=ROOT/'build/wifi-page'
SHOTS=('state-empty','state-error','state-offline','state-connected','state-name32','scan-start','scan-view','scan-error','scan-found')

def settings(flags,word=1,engine=1):
    w=struct.pack('<4320f4i2f',*[1.0]*4320,60,60,60,3,1.0,1.0)
    b=b'MAJELS1\0'+bytes((engine,4,flags,word))+(w if word else bytes(len(w)))
    return b+hashlib.sha256(b).digest()

def wifi_blob(ssid='abc',pin='0123'):
    return lab.seal(wifi_join.join_packet(ssid,'password'),pin)

def full_profile(pin='0123'):
    clock='S %d'%int(time.time())
    return wifi_blob(pin=pin)+lab.seal_assistant('sk-fixtureonly',pin,clock)

def install(root,blob):
    p=root/'tp-phone/wifi.v1'
    p.write_bytes(blob)
    p.chmod(0o600)

prepare=m11_flow.prepare
def prepared(root,data):
    prepare(root,data)
    name=root.name.split('-',2)[2]
    (root/'wifi-good.v1').write_bytes(wifi_blob())
    (root/'wifi-good.v1').chmod(0o600)
    if name not in ('states','scan'):install(root,full_profile() if name=='auto' else full_profile(lab.OPEN_PIN) if name in ('open','scankey') else wifi_blob())
    if name in ('auto','open'):
        # AUTO, local route, INTELLIGENCE OPENAI, Whisper chosen, taught word.
        p=root/'tp-phone/settings.v1'
        p.write_bytes(settings(2+4+32))
        p.chmod(0o600)
    (root/'net-mode').write_text('fail' if name=='open' else 'online')
    worker=r'''import sys,time,subprocess
from pathlib import Path
data=sys.stdin.buffer.read()
mode=Path("net-mode").read_text().strip() if Path("net-mode").exists() else "online"
if data.startswith((b"AUTO ",b"CODE ")):
    open("joins","ab").write(data[:4])
    if mode=="missing" and data.startswith(b"CODE "):
        print("WIFI AUTH NOT_FOUND",flush=True);sys.exit(1)
    if mode=="fail":
        print("WIFI FAIL",flush=True);sys.exit(1)
    if mode=="hang":
        time.sleep(120);sys.exit(0)
    print("WIFI ONLINE",flush=True)
    while True:time.sleep(3600)
elif data.startswith(b"SCAN"):
    if mode=="hang":
        time.sleep(120);sys.exit(0)
    print("WIFI SCAN TIMEOUT",flush=True);sys.exit(1)
else:
    sys.exit(subprocess.run([sys.executable,"-I",sys.argv[1],*sys.argv[2:]],input=data).returncode)
'''
    (root/'wifi-net.py').write_text(worker)
    exe=sys.executable
    (root/'camera.py').write_text(CAMERA)
    (root/'camera-test').write_text('#!/bin/sh\nexec %s -I %s/camera.py "$1"\n'%(exe,root))
    (root/'camera-test').chmod(0o755)
    (root/'net-test').write_text('#!/bin/sh\nexec %s -I %s/wifi-net.py %s/tests/m11_net.py "$@"\n'%(exe,root,ROOT))
    (root/'net-test').chmod(0o755)

CAMERA=r'''import os,signal,sys,time
mode=open("camera-mode").read().strip()
def end(sig,frame):
    signal.signal(signal.SIGTERM,signal.SIG_IGN)
    if mode=="slow":time.sleep(.5)
    open("camera-log","a").write("TERM\n");os._exit(0)
signal.signal(signal.SIGTERM,end)
def send(kind,data):os.write(1,kind+data)
def text(kind,s):send(kind,s.encode().ljust(32,b"\0"))
def code(name,secret):send(b"Q",name.ljust(33,b"\0")+secret.ljust(64,b"\0"))
view=bytes(x*2 for y in range(160) for x in range(120))
time.sleep(.6)          # as the real one, it needs a moment
open("camera-log","a").write(sys.argv[1]+"\n")
if mode=="rearbad" and sys.argv[1]=="rear":text(b"E","NO REAR CAMERA");sys.exit(1)
if mode=="rearonce" and open("camera-log").read()=="rear\n":text(b"E","CAMERA NOT READY");sys.exit(1)
if mode=="error":text(b"E","STREAMON SS1 ERRNO 22");sys.exit(1)
if mode=="crash":os.kill(os.getpid(),signal.SIGKILL)
if mode=="garbage":os.write(1,b"\xff"*5000);time.sleep(60)
send(b"V",view)
if mode=="hint":text(b"N","WPA3 NOT SUPPORTED")
if mode=="code":code(b"ProbeNetz",b"probepass");sys.exit(0)
if mode=="other":code(b"ab",b"another-pass");sys.exit(0)
while True:time.sleep(.1);send(b"V",view)
'''
compile_arm=m11_flow.compile_arm
def compiled(target,options,sources):
    s=(ROOT/'tests/m11_flow.c').read_text()
    for old,new in (('"../boot/lab.c"',f'"{ROOT}/boot/lab.c"'),
                    ('#ifdef M12_SCENARIOS\n',f'#include "{ROOT}/tests/wifi_page.h"\n#define M12_SCENARIOS WIFI_SCENARIOS\n#if 0\n'),
                    ('#else\n#define M12_SCENARIOS\n#endif','#endif')):
        assert s.count(old)==1,old
        s=s.replace(old,new)
    stage=target.parent/'stage.c'
    stage.write_text(s)
    compile_arm(target,options,[str(stage),'tests/wifi_page_render.c'])

def png(path,frames):
    """One vertical strip, RGBA, so the five shots stay readable."""
    w,h=1440,2560
    rows=[]
    for raw in frames:
        if len(raw)!=w*h*4:raise SystemExit('bad frame %d'%len(raw))
        for y in range(h):
            rows.append(b'\x00'+raw[y*w*4:(y+1)*w*4])
    raw=b''.join(rows)
    def chunk(tag,data):
        return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data)&0xffffffff)
    ihdr=struct.pack('>IIBBBBB',w,h*len(frames),8,6,0,0,0)
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',ihdr)+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))

m11_flow.prepare,m11_flow.compile_arm=prepared,compiled
def main():
    m11_flow.main(ALL,OUT,(),'WI-FI page from touch to display')
    png(OUT/'screens.png',[(OUT/f'{name}.rgba').read_bytes() for name in SHOTS])
    print('screens.png',OUT/'screens.png')

if __name__=='__main__':main()
