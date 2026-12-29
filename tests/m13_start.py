"""M13 start: privacy with an unusable local model, PIN while loading and
refused or late confirmations. Scenarios of tests/m13_start.h on the stage of
tests/m13_flow.py (ARM64 under QEMU, simulated clock, touches and network),
then two ends of the ARM64 service as a real process. No device, no network.
  python3 tests/m13_start.py [scenario ...]     frames under build/m13/start
"""
import signal,subprocess,sys,tempfile,time,types
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent))
import m11_flow,m13_flow
from m11_flow import ROOT

ALL=['s-text','s-auto','s-auto-closed','s-damaged','s-incomplete','s-storage','s-short','s-dir','s-link','s-half','s-half-whisper','s-whisper','s-refused','s-reading','s-choice','s-mic','s-turn',
     's-pin','s-again','s-late','s-cancel']
base,compile_stage=m13_flow.prepared,m11_flow.compile_arm
def prepared(root,data):
    base(root,data)
    name=root.name.split('-',2)[2];stt=root/'tp-phone/stt'
    if name in ('s-turn','s-again','s-late'):return
    if name in ('s-pin','s-cancel'):
        if name=='s-pin':(root/'slow-whisper').touch()
        p=root/'tp-phone/wifi.v1';p.write_bytes(m13_flow.PROFILE);p.chmod(0o600)
        return
    if name in ('s-short','s-half','s-whisper'):
        # Parakeet with a wrong length or only one of its files.
        if name=='s-half':(stt/'model-b').unlink()
        else:(stt/'model-b').write_bytes((stt/'model-b').read_bytes()[:-1])
        if name!='s-whisper':
            for f in ('engine','model'):(stt/f).unlink()
        return
    if name in ('s-dir','s-link'):
        # Complete Parakeet that cannot be opened: directory, file entry.
        for f in ('engine','model'):(stt/f).unlink()
        if name=='s-dir':stt.chmod(0o755)
        if name=='s-link':
            for f in ('engine-b','model-b'):(stt/f).rename(root/f);(stt/f).symlink_to(root/f)
        return
    for f in ('engine-b','model-b'):(stt/f).unlink()
    if name=='s-half-whisper':(stt/'model').unlink();return
    if name=='s-incomplete':(stt/'model').unlink()
    else:
        b=bytearray((stt/'model').read_bytes());b[200_000]^=1;(stt/'model').write_bytes(b)
    if name in ('s-refused','s-reading'):(root/'refused').write_text('2')
    else:(root/'slow-whisper').touch()
def compiled(target,options,sources):
    # m13_flow.py writes the stage and compiles it; only its list grows.
    inner=m13_flow.compile_arm
    def add(target,options,sources):
        stage=Path(sources[0]);s=stage.read_text()
        old='#define M12_SCENARIOS M13_SCENARIOS\n';assert s.count(old)==1
        stage.write_text(s.replace(old,f'#include "{ROOT}/tests/m13_start.h"\n#define M12_SCENARIOS M13_SCENARIOS START_SCENARIOS\n'))
        inner(target,options,sources)
    m13_flow.compile_arm=add
    try:compile_stage(target,options,sources)
    finally:m13_flow.compile_arm=inner
m11_flow.prepare,m11_flow.compile_arm=prepared,compiled

# A failure names the answer in display bytes, which are not always UTF-8.
m11_flow.sp=types.SimpleNamespace(PIPE=subprocess.PIPE,run=lambda *a,**k:subprocess.run(*a,**k,**({'errors':'replace'} if k.get('text') else {})))

def process():
    """Signed recovery while Whisper is copied, and a crash while closing."""
    sys.argv.append('--arm')
    import m11_engine
    m11_engine.m11_flow=m11_flow
    m11_flow.compile_arm=m13_flow.compile_arm
    from m11_engine import KEY,Service,build,lab
    binary=build(ROOT/'build/m13/start-service')
    with tempfile.TemporaryDirectory(prefix='m13-') as work:
        s=Service(binary,work)
        try:
            s.storage();assert s.install('EM')=='READY'
            s.recovery()
            for f in ('engine','model'):(s.root/'run-stt'/f).unlink()
            s.put('slow-whisper','');s.start()
            assert s.status().startswith('LAB STT LOADING') or 'LOADING' in s.status(),s.status()
            s.recovery()
            print('Signed USB recovery while Whisper Base is copied: exit code 0 PASS')
            s.put('slow-whisper');s.put('storage-busy','');s.start()
            s.open_settings();s.tap(47);s.tap(49)
            s.until(lambda:s.lines('panel-test')[-1]=='PAGE 5','question')
            time.sleep(.6);s.tap(51)
            s.until(lambda:'POWER 18' in s.lines('panel-test'),'closing')
            s.p.send_signal(signal.SIGKILL)
            assert s.p.wait(timeout=5)==-signal.SIGKILL
            print('Killed while closing for POWER OFF: a signal, not the wish PASS')
            assert not s.calls()
        finally:s.end()

if __name__=='__main__':
    names=[a for a in sys.argv[1:] if a!='process']
    if names or 'process' not in sys.argv:m11_flow.main(ALL,ROOT/'build/m13/start',(),'M13 start, privacy and refusals')
    if not names:process()
