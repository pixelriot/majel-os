"""M11: Parakeet in the service over the signed USB path. PTY, own test key,
fixtures, no device: upload, selection, both engines, every refusal.

  python3 tests/m11_engine.py --arm [part ...]   ARM64 service under QEMU
Parts run independently, each with its own service and directory:
  upload   kinds B and N: signature, range, offset, wrong hash, interruption,
           replacement; the installed files and Whisper stay intact
  engines  selection, one engine per recording, restart, damaged file,
           memory limits before the copy and before the run
  abort    exit 27, crash, late text, timeout, Home, lock, recovery
  full     a full partition (needs unprivileged user namespaces with tmpfs)
"""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import hashlib,os,pty,random,re,subprocess as sp,sys,tempfile,time,tty
os.chdir(Path(__file__).resolve().parents[1])
sys.path.insert(0,str(Path.cwd()))
import lab,wifi_join

ARM='--arm' in sys.argv
PARTS=('upload','engines','abort','full')
sha=lambda data:hashlib.sha256(data).hexdigest()
engine=f'#!{sys.executable} -I\n'+Path('tests/stt_fixture.py').read_text()
FILES={'E':engine.encode(),'M':random.Random(9).randbytes(1_300_000),
       'B':(engine+'# Parakeet\n').encode(),'N':random.Random(10).randbytes(3_400_000),
       'C':(engine+'# tinyasr\n').encode(),'O':random.Random(11).randbytes(2_300_000)}
NAMES={'E':'STT_ENGINE','M':'STT_MODEL','B':'STT_B_ENGINE','N':'STT_B_MODEL','C':'STT_C_ENGINE','O':'STT_C_MODEL'}
KEY=lab.Ed25519PrivateKey.generate()
MIB=1024

def build(out):
    inc=out/'inc';inc.mkdir(parents=True,exist_ok=True)
    (inc/'lab-key.inc').write_text(','.join(map(str,KEY.public_key().public_bytes_raw())))
    for name,kinds in (('stt-manifest.inc','EM'),('stt-manifest-b.inc','BN'),('stt-manifest-c.inc','CO')):
        (inc/name).write_text(''.join(f'#define {NAMES[k]}_SIZE {len(FILES[k])}L\n#define {NAMES[k]}_SHA256 "{sha(FILES[k])}"\n' for k in kinds))
    if ARM:
        import m11_flow
        m11_flow.compile_arm(out/'service',[f'-I{inc}'],['boot/lab.c'])
        return ['qemu-aarch64-static','-L',str(Path('build/wpa').resolve()),str((out/'service').resolve())]
    sp.run(['cc','-Wall','-Werror','-DLAB_TEST',f'-I{inc}','boot/lab.c','-lcrypto','-o',out/'service'],check=True)
    return [str((out/'service').resolve())]

class Service:
    def __init__(self,binary,root):
        self.binary,self.root=binary,Path(root)
        r=self.root
        (r/'net-test').write_text(f'#!/bin/sh\necho "$*" >> net-calls\nexec {sys.executable} {Path("tests/lab_net_fixture.py").resolve()} "$@"\n')
        (r/'net-test').chmod(0o755)
        (r/'expected-model').write_text(sha(FILES['M']));(r/'expected-model-b').write_text(sha(FILES['N']))
        (r/'expected-model-c').write_text(sha(FILES['O']))
        os.mkfifo(r/'touch-test')
        self.memory(3000)
        self.host,self.device=pty.openpty();tty.setraw(self.device)
        self.start()
    def start(self):
        seen=len(self.lines('panel-test'))
        self.p=sp.Popen(self.binary,stdin=self.device,cwd=self.root)
        assert lab.request(self.host,'status')=='READY'
        # The first touch only leaves the start animation, if it is still on.
        if 'BOOT 0' not in self.lines('panel-test')[seen:]:self.tap(1)
        self.until(lambda:'BOOT 0' in self.lines('panel-test')[seen:],'start picture gone')
    def end(self):
        if self.p.poll() is None:self.p.kill();self.p.wait()
        os.close(self.host);os.close(self.device)
    def recovery(self):
        assert lab.request(self.host,'recovery',key=KEY)=='LAB RECOVERY'
        assert self.p.wait(timeout=5)==0
        self.leftover()
    def leftover(self):
        time.sleep(.3)
        for f in Path('/proc').glob('[0-9]*/cwd'):
            try:cwd=os.readlink(f);cmd=(f.parent/'cmdline').read_bytes()
            except OSError:continue
            assert not (cwd==str(self.root) and b'run-stt' in cmd),cmd
    def memory(self,mib):
        p=self.root/'meminfo-test'
        q=self.root/'meminfo-new'
        q.write_text('MemTotal: 3700000 kB\n'+('' if mib is None else f'MemAvailable: {mib*MIB} kB\n'));q.rename(p)
    def lines(self,name='screen-test'):
        p=self.root/name
        return p.read_text(encoding='latin-1').splitlines() if p.exists() else []
    def until(self,test,what,seconds=12):
        end=time.monotonic()+seconds
        while time.monotonic()<end:
            if test():return
            time.sleep(.05)
        raise AssertionError((what,self.lines()[-6:],self.lines('panel-test')[-6:],self.status()))
    def tap(self,*codes):
        with (self.root/'touch-test').open('wb',buffering=0) as t:t.write(bytes(codes))
        time.sleep(.2)
    def put(self,name,text=None):
        p=self.root/name
        if text is None:p.unlink(missing_ok=True)
        else:p.write_text(text)
    def status(self):return lab.stt_status(self.host,False,KEY)
    def field(self,name):return re.search(rf'\b{name}=(\S+)',self.status())[1]
    def chunk(self,kind,at,data,key=None):return lab.stt_chunk(self.host,kind.encode(),at,data,key or KEY)
    def install(self,kinds):
        src=self.root/'src';src.mkdir(exist_ok=True)
        files=[]
        for k in kinds:
            (src/k).write_bytes(FILES[k]);files.append((k.encode(),src/k,NAMES[k]))
        return lab.stt_install(self.host,KEY,files,{NAMES[k]:(len(FILES[k]),sha(FILES[k])) for k in kinds})
    def engines(self):return (self.root/'engines').read_text() if (self.root/'engines').exists() else ''
    def calls(self):return len(self.lines('net-calls'))
    def text_only(self,said,expect=None):
        seen=len(self.lines())
        self.put('stt-say',said);(self.root/'finish-clip').touch()
        self.tap(38)
        if expect:self.until(lambda:expect in self.lines()[seen:],expect)
        return seen
    def mode(self):return [l for l in self.lines() if l.startswith('MODE ')][-1]
    def ready(self):
        """Whisper and Parakeet installed, LOCAL selected, INTELLIGENCE off."""
        self.storage()
        assert self.install('EM')=='READY'
        assert self.install('BN')=='INSTALLED'
        self.tap(29);self.until(lambda:self.mode()=='MODE 1 1','local')
        self.tap(32)
    def storage(self):assert lab.storage(self.host,True,KEY)[0]
    def open_speech(self):
        self.open_settings();self.tap(58)
        self.until(lambda:self.lines('panel-test')[-1]=='PAGE 8','speech')
    def close_speech(self):
        self.tap(43);self.tap(40)
    def open_settings(self):
        # From the result of a one-shot the gear leads to SYSTEM TESTS first,
        # from there over SPEECH.
        self.tap(39)
        for page in ('PAGE 2','PAGE 8'):
            if self.lines('panel-test')[-1]==page:self.tap(43)
        self.until(lambda:self.lines('panel-test')[-1]=='PAGE 1','settings')
    def parakeet(self):
        self.open_speech();self.tap(45)
        self.until(lambda:self.field('parakeet')=='READY','copy');self.close_speech()

def upload(s):
    s.storage()
    assert s.install('EM')=='READY'
    stt=s.root/'tp-phone/stt'
    old={n:(stt/n).read_bytes() for n in ('engine','model')}
    def denied(kind,at,data):
        try:s.chunk(kind,at,data,lab.Ed25519PrivateKey.generate())
        except RuntimeError as err:assert str(err)=='LAB DENIED'
        else:raise AssertionError('unsigned chunk accepted')
    B,N=FILES['B'],FILES['N'];C=lab.STT_CHUNK
    denied('B',0,B[:100]);denied('N',0,N[:100])
    assert s.field('parakeet')=='MISSING'
    assert s.chunk('N',len(N),b'x')==['ERROR','RANGE','0']
    assert s.chunk('N',C,N[C:2*C])[:2]==['ERROR','OFFSET']
    # Each kind only accepts its own pinned bytes, never the other engine's.
    assert s.chunk('B',0,B[:-1]+b'#')==['ERROR','HASH','0']
    assert s.chunk('B',0,(FILES['E']+b' '*len(B))[:len(B)])==['ERROR','HASH','0']
    assert not (stt/'.engine-b-new').exists() and not (stt/'engine-b').exists()
    assert s.chunk('B',0,B)==['STORED','B','MISSING']
    # Interrupted after the first block, then from the start again.
    assert s.chunk('N',0,N[:C])==['PART',str(C)]
    assert s.chunk('N',C+7,N[C:2*C])==['ERROR','OFFSET',str(C)]
    assert not (stt/'model-b').exists() and s.field('parakeet')=='MISSING'
    assert s.install('N')=='INSTALLED'
    assert (stt/'model-b').read_bytes()==N and (stt/'model-b').stat().st_mode&0o777==0o600
    assert not (s.root/'run-stt-b').exists() or not list((s.root/'run-stt-b').iterdir())   # stored, not loaded
    # A damaged block in the middle, a restart in between: the old file stays.
    s.chunk('N',0,N[:C]);s.chunk('N',C,b'\0'*C)
    s.chunk('N',2*C,N[2*C:3*C])
    assert s.chunk('N',3*C,N[3*C:])==['ERROR','HASH','0']
    assert (stt/'model-b').read_bytes()==N and not (stt/'.model-b-new').exists()
    s.chunk('N',0,N[:C]);s.recovery();s.start()
    assert s.chunk('N',C,N[C:2*C])[:2]==['ERROR','OFFSET']     # hash state is gone, no silent resume
    assert s.status().startswith('READY') and s.field('engine')=='PARAKEET'      # M12: selected at start
    s.until(lambda:s.field('parakeet')=='READY','stored file still valid')
    assert {n:(stt/n).read_bytes() for n in old}==old
    # While the microphone is open a block is refused, not queued.
    s.tap(32) if 'INTELLIGENCE OPENAI' in s.lines()[-2:] else None
    s.tap(38);s.until(lambda:s.lines('panel-test')[-1]=='RUN 1','recording')
    try:s.chunk('N',0,N[:C]);raise AssertionError('accepted while recording')
    except RuntimeError as err:assert str(err)=='LAB BUSY'
    s.tap(4)
    print('Upload of B and N: unsigned, range, offset, wrong hash, foreign file, interruption, restart, busy microphone PASS')

def engines(s):
    s.ready()
    assert s.field('engine')=='WHISPER' and s.field('parakeet')=='INSTALLED'
    s.text_only('Eins','LOCAL EINS')
    s.parakeet()
    ram=s.root/'run-stt-b'
    assert (ram/'engine').stat().st_mode&0o777==0o555 and (ram/'model').stat().st_mode&0o777==0o444
    assert (ram/'model').read_bytes()==FILES['N'] and (s.root/'run-stt/model').read_bytes()==FILES['M']
    s.text_only('Zwei','LOCAL ZWEI')
    line=s.status()
    assert ' engine=PARAKEET last=PARAKEET ' in line and re.search(r' copy=100% copy_ms=\d+ avail_mib=3000 run_avail_mib=3000 threads=4 ',line),line
    assert 'Zwei' not in line and 'ZWEI' not in line
    # The run needs worker and reserve only, the finished copy is not counted twice.
    s.memory(1024);s.text_only('Drei','LOCAL DREI')
    s.memory(1023);s.text_only('Vier','ANSWER NOT ENOUGH MEMORY FOR PARAKEET')
    s.memory(None);s.text_only('Vier','ANSWER MEMORY UNKNOWN / PARAKEET NOT STARTED')
    assert s.engines()=='WBB' and s.mode()=='MODE 1 1'
    # Back to Whisper: works with little memory, frees the copy, keeps the files.
    s.open_speech();s.tap(45);s.close_speech()
    assert s.field('engine')=='WHISPER' and not list(ram.iterdir())
    s.text_only('Fuenf','LOCAL FUENF')
    # Before the copy: 468 + 512 + 512 MiB. Refused with the reason, no fallback.
    def choose(mib,state):
        s.memory(mib);s.open_speech();s.tap(45)
        s.until(lambda:s.field('parakeet')==state,state);s.close_speech()
    choose(1491,'MEMORY')
    assert s.field('engine')=='PARAKEET' and not list(ram.iterdir())
    s.text_only('Sechs','ANSWER LOCAL MODEL NOT READY')
    s.memory(3000)
    s.open_speech();s.tap(45);s.close_speech()
    choose(None,'MEMORY');s.open_speech();s.tap(45);s.close_speech()
    choose(1492,'READY')
    # Memory lost during the copy: cleaned up.
    s.open_speech();s.tap(45);s.memory(3000);s.put('slow-load','');s.tap(45)
    s.until(lambda:s.field('parakeet')=='LOADING','loading')
    assert lab.request(s.host,'status')=='READY'            # USB answers meanwhile
    assert lab.profile(s.host,'wifi-status',b'',KEY)=='EMPTY'   # and USERDATA is free for it
    s.memory(900);s.until(lambda:s.field('parakeet')=='MEMORY','lost memory');s.put('slow-load')
    assert not list(ram.iterdir())
    # Cancel while loading, by choosing Whisper.
    s.tap(45);s.memory(3000);s.put('slow-load','');s.tap(45);s.until(lambda:s.field('parakeet')=='LOADING','loading again')
    s.tap(45);s.put('slow-load')
    assert s.field('engine')=='WHISPER' and s.field('parakeet')=='INSTALLED' and not list(ram.iterdir())
    assert s.engines()=='WBBW' and not s.calls()
    # M12: after a restart Parakeet again (M11: Whisper), always from a fresh
    # checked copy, also when the RAM copy was left behind.
    s.tap(45);s.until(lambda:s.field('parakeet')=='READY','copy');s.recovery()
    s.start()
    assert s.field('engine')=='PARAKEET'
    s.until(lambda:s.field('parakeet')=='READY','copy after restart')
    s.open_speech();s.tap(45);s.close_speech()
    assert s.field('engine')=='WHISPER' and s.field('parakeet')=='INSTALLED' and not list(ram.iterdir())
    # A damaged file of the right length is found while copying.
    p=s.root/'tp-phone/stt/model-b';data=bytearray(p.read_bytes());data[2_000_000]^=1;p.write_bytes(data)
    s.open_speech();s.tap(45);s.until(lambda:s.field('parakeet')=='DAMAGED','damaged')
    assert not list(ram.iterdir()) and s.status().startswith('READY')
    s.tap(45);s.close_speech();s.text_only('Sieben','LOCAL SIEBEN')
    assert s.install('N')=='INSTALLED'
    s.parakeet();s.text_only('Acht','LOCAL ACHT')
    assert s.engines()=='WBBWWB'
    print('Selection, one engine per recording, memory limits, cancel, restart, damaged file, no network PASS')

def abort(s):
    s.ready();s.parakeet()
    n=0
    for mode,message in (('fail27','ANSWER LOCAL TEXT INCOMPLETE / TRY AGAIN'),('crash','ANSWER LOCAL TRANSCRIPTION FAILED'),
                         ('empty','ANSWER NO SPEECH RECOGNIZED'),('error-exit','ANSWER LOCAL TRANSCRIPTION FAILED')):
        s.put('stt-mode',mode);seen=s.text_only('Geheim',message);n+=1
        time.sleep(.3)
        assert not any('GEHEIM' in l for l in s.lines()[seen:]) and s.engines()=='B'*n,(mode,s.engines())   # never twice
    waiting=s.root/'stt-waiting'
    def late():
        waiting.unlink(missing_ok=True);s.put('stt-mode','late')
        seen=s.text_only('Geheim');s.until(waiting.exists,'late worker');return seen
    seen=late();s.tap(31);s.until(lambda:'SHELL HOME' in s.lines()[seen:],'Home')
    time.sleep(.3);assert not any('GEHEIM' in l for l in s.lines()[seen:]);s.leftover()
    s.put('short-limit','');seen=late()
    s.until(lambda:'ANSWER NO RESPONSE IN TIME' in s.lines()[seen:],'timeout');s.put('short-limit');s.leftover()
    # The gear is locked while a text is made, and cancel leads back to the page.
    seen=late();s.tap(39);assert 'PAGE 1' not in s.lines('panel-test')[-1:]
    s.tap(6);s.until(lambda:s.lines('panel-test')[-1]=='PAGE 2','cancel returns');s.leftover();s.tap(43);s.close_speech()
    # PIN dialog: a saved profile locks the display and ends the run.
    sealed=lab.seal(wifi_join.join_packet('abc','password'),'0123')
    s.put('stt-mode');assert lab.profile(s.host,'wifi-setup',sealed,KEY)=='LOCKED'
    s.tap(20,10,11,12,21);s.until(lambda:lab.profile(s.host,'wifi-status',b'',KEY)=='ONLINE','online',20)
    calls=s.calls()
    s.text_only('Neun','LOCAL NEUN')
    assert s.calls()==calls and s.field('parakeet')=='READY'
    # Recovery during a run and during a copy leaves nothing behind.
    late();s.recovery();s.put('stt-mode');s.start()
    s.until(lambda:lab.profile(s.host,'wifi-status',b'',KEY)=='ONLINE','online again',20)
    s.until(lambda:s.field('parakeet')=='READY','copy at start');s.open_speech();s.tap(45)
    s.put('slow-load','');s.tap(45);s.until(lambda:s.field('parakeet')=='LOADING','loading')
    s.recovery();s.start()
    assert s.field('parakeet')=='LOADING' and not (s.root/'run-stt-b/model').exists()
    s.put('slow-load')
    print('Exit 27, crash, empty, late text, Home, timeout, cancel, unlock, recovery during run and copy PASS')

def full(s):
    """Runs inside a small tmpfs, see main()."""
    s.storage();assert s.install('EM')=='READY';assert s.install('B')=='MISSING'
    stt=s.root/'tp-phone/stt';C=lab.STT_CHUNK;N=FILES['N']
    # Not enough room is noticed before the first byte is written.
    filler=s.root/'filler'
    def room_for(size):
        filler.unlink(missing_ok=True)
        v=os.statvfs(s.root);filler.write_bytes(bytes(max(0,v.f_bavail*v.f_frsize-size)))
    room_for(2*C)
    assert s.chunk('N',0,N[:C])==['ERROR','SPACE','0'] and not (stt/'.model-b-new').exists()
    # The partition fills up between two blocks.
    room_for(len(N)+C//2);assert s.chunk('N',0,N[:C])==['PART',str(C)]
    (s.root/'filler2').write_bytes(bytes(len(N)-C))
    assert s.chunk('N',C,N[C:2*C])==['ERROR','WRITE','0'] and not (stt/'.model-b-new').exists()
    (s.root/'filler2').unlink();filler.unlink()
    assert s.status().startswith('READY') and (stt/'engine-b').read_bytes()==FILES['B']
    assert s.install('N')=='INSTALLED'
    print('Full partition before and during the upload: rest removed, installed files intact PASS')

def child(name,binary):
    if name=='full':
        work=Path(tempfile.gettempdir())/'work';work.mkdir()
        s=Service(binary,work)
        try:full(s)
        finally:s.end()
        return
    with tempfile.TemporaryDirectory(prefix='m11-') as work:
        s=Service(binary,work)
        try:globals()[name](s)
        finally:s.end()

def main():
    names=[a for a in sys.argv[1:] if a in PARTS] or PARTS
    if '--child' in sys.argv:
        KEY_FILE=Path(os.environ['M11_KEY'])
        global KEY
        KEY=lab.Ed25519PrivateKey.from_private_bytes(KEY_FILE.read_bytes())
        return child(names[0],os.environ['M11_BINARY'].split('\n'))
    with tempfile.TemporaryDirectory(prefix='m11-key-') as private:
        key=Path(private)/'test-key';key.write_bytes(KEY.private_bytes_raw())
        binary=build(Path('build/m11/engine'))
        env={**os.environ,'M11_KEY':str(key),'M11_BINARY':'\n'.join(binary)}
        def one(name):
            cmd=[sys.executable,__file__,'--child',name]
            if name=='full':cmd=['unshare','-Urm','sh','-c','d=$(mktemp -d /tmp/m11-full.XXXXXX) && mount -t tmpfs -o size=16m m11 "$d" && TMPDIR="$d" "$@"; r=$?; umount "$d"; rmdir "$d"; exit $r','x',*cmd]
            t=time.monotonic()
            r=sp.run(cmd,env=env,stdout=sp.PIPE,stderr=sp.STDOUT,text=True)
            return name,r.returncode,r.stdout,time.monotonic()-t
        bad=0
        with ThreadPoolExecutor(len(names)) as pool:
            for name,rc,out,t in pool.map(one,names):
                print(out,end='')
                if rc:bad=1;print(f'{name}: FAIL after {t:.0f} s')
    if bad:sys.exit(1)
    print('M11 Parakeet service PASS')

if __name__=='__main__':main()
