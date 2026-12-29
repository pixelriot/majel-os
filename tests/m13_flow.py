"""M13: the scenarios of tests/m13_flow.h on the stage of tests/m11_flow.py.
Real service and renderer on ARM64 under QEMU, simulated clock and touches.
No device, no network. The stage gets the scenarios and the exit code of the
service through a copy under build/m13/flow, tests/m11_flow.c stays as it is.
  python3 tests/m13_flow.py [scenario ...]
"""
import hashlib,struct,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent))
import m11_flow
from m11_flow import ROOT
sys.path.insert(0,str(ROOT))
import lab,wifi_join

# Settings of the last run: REPLIES 1, AUTO 2, route LOCAL 4 or OPENAI 8,
# INTELLIGENCE OFF 16 or OPENAI 32.
BACK={'back':43,'back-local':39,'back-active':36,'back-tap':38,'back-damaged':38,'back-word':38,'back-old':1,'back-gone':20}
ALL=['keep',*BACK,'restart','off','recovery','dark','dark-stuck','cancel','double','busy','jobs','volume','words','pin','splash','pin-volume','pin-off',
     'empty','model','profile','refused']
OUT=ROOT/'build/m13/flow'
def settings(flags,word=1,engine=1):
    """A file as boot/lab_settings.h writes it, with a flat synthetic word."""
    w=struct.pack('<4320f4i2f',*[1.0]*4320,60,60,60,3,1.0,1.0)
    b=b'MAJELS1\0'+bytes((engine,4,flags,word))+(w if word else bytes(len(w)))
    return b+hashlib.sha256(b).digest()
PROFILE=lab.seal(wifi_join.join_packet('abc','password'),'0123')
prepare=m11_flow.prepare
def prepared(root,data):
    prepare(root,data)
    name=root.name.split('-',2)[2]
    stt=root/'tp-phone/stt'
    def profile(blob):
        p=root/'tp-phone/wifi.v1';p.write_bytes(blob);p.chmod(0o600)
    (root/'meminfo-test').write_text('MemTotal: 3700000 kB\nMemAvailable: 3000000 kB\n')
    if name.startswith('pin') or name in ('model','splash'):(root/'slow-whisper').touch()
    if name.startswith('pin') or name=='splash':profile(PROFILE)
    if name in BACK:
        profile(PROFILE);(root/'slow-whisper').touch()
        p=root/'tp-phone/settings.v1';p.write_bytes(settings(BACK[name],name!='back-word'));p.chmod(0o600)
    if name=='back-damaged':
        for f in ('engine-b','model-b'):(stt/f).unlink()
        b=bytearray((stt/'model').read_bytes());b[200_000]^=1;(stt/'model').write_bytes(b)
    if name=='profile':profile(PROFILE[:-1])
    if name=='refused':(root/'refused').write_text('2')
    if name=='model':
        for f in ('engine-b','model-b'):(stt/f).unlink()
        b=bytearray((stt/'model').read_bytes());b[200_000]^=1;(stt/'model').write_bytes(b)
    if name in ('empty','back-gone'):
        for f in stt.iterdir():f.unlink()
compile_arm=m11_flow.compile_arm
def compiled(target,options,sources):
    s=(ROOT/'tests/m11_flow.c').read_text()
    for old,new in (('"../boot/lab.c"',f'"{ROOT}/boot/lab.c"'),
                    ('#ifdef M12_SCENARIOS\n',f'#include "{ROOT}/tests/m13_flow.h"\n#define M12_SCENARIOS M13_SCENARIOS\n#if 0\n'),
                    ('#else\n#define M12_SCENARIOS\n#endif','#endif'),
                    ('    lab_service_main();\n    fputs("service ended\\n",stderr);\n','    m13_before();\n    m13_ended(lab_service_main());\n')):
        assert s.count(old)==1,old
        s=s.replace(old,new)
    stage=target.parent/'stage.c';stage.write_text(s)
    compile_arm(target,options,[str(stage),'tests/m13_render.c'])
m11_flow.prepare,m11_flow.compile_arm=prepared,compiled
if __name__=='__main__':m11_flow.main(ALL,OUT,(),'M13 flow from touch to exit code')
