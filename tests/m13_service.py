"""M13: the ARM64 service as a real process. PTY, own test key, no device.
The exit code after a confirmed wish, a crash is no wish, both existing ways
into recovery, and signed packages with every operation code never end in one.
"""
import os,resource,signal,sys,tempfile,time
from pathlib import Path
sys.argv.append('--arm')
sys.path.insert(0,str(Path(__file__).resolve().parent))
import m11_engine
from m11_engine import KEY,Service,build,lab
import usb_link

PAGE,RESTART,OFF,RECOVERY,CONFIRM,CANCEL=47,48,49,50,51,52
resource.setrlimit(resource.RLIMIT_CORE,(0,0))
binary=build(m11_engine.Path('build/m13/service'))
with tempfile.TemporaryDirectory(prefix='m13-') as work:
    s=Service(binary,work)
    try:
        s.storage()
        def ask(code):
            s.open_settings();s.tap(PAGE);s.tap(code)
            s.until(lambda:s.lines('panel-test')[-1]=='PAGE 5','question')
        for code,end in ((RESTART,81),(OFF,82),(RECOVERY,0)):
            ask(code);s.tap(CANCEL);s.until(lambda:s.lines('panel-test')[-1]=='PAGE 1','cancel');s.tap(40)
            ask(code);time.sleep(.6);s.tap(CONFIRM)
            assert s.p.wait(timeout=5)==end,(code,s.p.returncode)
            s.leftover();s.start()
        print('Three confirmed actions as a process: exit codes 81, 82 and 0, cancel ends nothing PASS')
        # Busy: stays alive, USB answers again, signed recovery works.
        s.put('storage-busy','')
        ask(OFF);time.sleep(.6);s.tap(CONFIRM)
        s.until(lambda:any('STORAGE IS BUSY' in l for l in s.lines()),'busy')
        assert s.p.poll() is None and lab.request(s.host,'status')=='READY'
        s.recovery();s.put('storage-busy');s.start()
        print('Busy storage: service goes on, signed USB recovery PASS')
        # Every operation code with a payload that names the actions.
        for op in range(256):
            if op==ord('X'):continue
            for data in (b'',b'POWER OFF'):
                _,nonce=lab.challenge(s.host)
                usb_link.transmit(s.host,lab.package(KEY,nonce,bytes([op]),data))
                time.sleep(.01)
            assert s.p.poll() is None,op
        assert lab.request(s.host,'status') in ('READY','RUNNING','LIVE')
        print('Signed USB commands: only the existing recovery order ends the service PASS')
        ask(OFF)
        os.kill(s.p.pid,signal.SIGSEGV)
        assert s.p.wait(timeout=5)==-signal.SIGSEGV
        print('Crash on the question page is a signal, not a wish PASS')
    finally:s.end()
