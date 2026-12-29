"""M11: run the scenarios of tests/m11_flow.c on ARM64 under QEMU.

Every scenario gets its own directory with synthetic speech
(tests/speech_synth.py), a test manifest and both stand-in workers, so they
can run at the same time. Counted: microphone openings and closings, local
workers, network workers. No device, no network, no recordings.
  python3 tests/m11_flow.py [scenario ...]     frames under build/m11/flow
"""
import hashlib,os,random,shutil,struct,subprocess as sp,sys,tempfile,time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parent))
from speech_synth import RATE,say,room,speaker,stereo

ROOT=Path(__file__).resolve().parents[1]
os.chdir(ROOT)
ALL=['settings','auto','race-gear','race-stop','active','screen','logbook','tests','errors','spoken','parakeet','tinyasr','mirror']

def speech():
    rng=np.random.default_rng(7)
    out=[]
    def record(rid,*parts):
        data=stereo(np.concatenate(parts),rng)
        out.append(struct.pack('<II',rid,len(data)//4)+data)
    teach=[room(1.0,rng)]
    for _ in range(3):teach+=[say('computer',rng,**speaker(rng)),room(1.0,rng)]
    record(0,*teach)
    s=speaker(rng)
    record(1,room(.5,rng),say('computer',rng,**s),say('zeig mir den ram',rng,**s))
    record(2,room(.5,rng),say('computer',rng,**s))
    record(3,room(.8,rng),say('zeig mir den ram',rng,**s))
    record(4,room(5.0,rng))                       # between the utterances
    return b''.join(out)

def prepare(root,data):
    (root/'speech.bin').write_bytes(data)
    (root/'net-test').write_text(f'#!/bin/sh\nexec {sys.executable} -I {ROOT}/tests/m11_net.py "$@"\n')
    (root/'net-test').chmod(0o755)
    for d in (root/'tp-phone',root/'tp-phone/stt'):d.mkdir(mode=0o700)
    marker=root/'tp-phone/lab-id';marker.write_text('TPLAB01 '+'0'*32);marker.chmod(0o600)
    for name,data in FILES.items():
        if name.endswith('-c'):continue              # only for its own scenario
        p=root/'tp-phone/stt'/name
        p.write_bytes(data);p.chmod(0o600)
    for suffix in ('','-b','-c'):(root/('expected-model'+suffix)).write_text(hashlib.sha256(FILES['model'+suffix]).hexdigest())

engine=f'#!{sys.executable} -I\n'+Path('tests/stt_fixture.py').read_text()
FILES={'engine':engine.encode(),'model':random.Random(9).randbytes(300_000),
       'engine-b':(engine+'# Parakeet\n').encode(),'model-b':random.Random(11).randbytes(3_000_000),
       'engine-c':(engine+'# tinyasr\n').encode(),'model-c':random.Random(12).randbytes(200_000)}

def compile_arm(target,options,sources):
    """Test build of the service against the pinned ARM64 libraries."""
    lib=Path('build/screen-sysroot/usr/lib')
    lld=shutil.which('ld.lld') or next(str(p) for base in (Path.home()/'.rustup/toolchains',Path('/opt/intel')) if base.exists() for p in base.rglob('ld.lld'))
    sp.run(['clang','--target=aarch64-linux-musl','--sysroot=build/screen-sysroot','-Os','-Wall','-Werror','-fPIE','-pie',
            '-nostdlib','-fuse-ld='+lld,'-Wl,--dynamic-linker=/lib/ld-musl-aarch64.so.1','-DLAB_TEST','-DLAB_QEMU',*options,
            str(lib/'Scrt1.o'),str(lib/'crti.o'),*sources,
            'build/wpa/lib/libssl.so.3','build/wpa/lib/libcrypto.so.3','build/wpa/lib/libc.musl-aarch64.so.1',str(lib/'crtn.o'),
            '-o',str(target)],check=True)

def build(out,options=()):
    inc=out/'inc';inc.mkdir(parents=True,exist_ok=True)
    (inc/'lab-key.inc').write_text(','.join(['0']*32))
    for name,prefix,suffix in (('stt-manifest.inc','STT',''),('stt-manifest-b.inc','STT_B','-b'),('stt-manifest-c.inc','STT_C','-c')):
        (inc/name).write_text(''.join(
            f'#define {prefix}_{part.upper()}_SIZE {len(FILES[part+suffix])}L\n'
            f'#define {prefix}_{part.upper()}_SHA256 "{hashlib.sha256(FILES[part+suffix]).hexdigest()}"\n' for part in ('engine','model')))
    compile_arm(out/'flow',['-DLAB_RENDER',f'-I{inc}',*options],['tests/m11_flow.c','tests/m11_render.c'])

def main(every=ALL,out=ROOT/'build/m11/flow',options=(),title='M11 flow from touch to display'):
    names=sys.argv[1:] or every
    out.mkdir(parents=True,exist_ok=True)
    build(out,options)
    data=speech()
    def one(name):
        with tempfile.TemporaryDirectory(prefix='m11-',suffix='-'+name) as work:
            root=Path(work);prepare(root,data)
            if name=='tinyasr':
                for f in ('engine-c','model-c'):
                    p=root/'tp-phone/stt'/f;p.write_bytes(FILES[f]);p.chmod(0o600)
            t=time.monotonic()
            r=sp.run(['qemu-aarch64-static','-L',str(ROOT/'build/wpa'),str(out/'flow'),name],cwd=root,
                     stdout=sp.PIPE,stderr=sp.PIPE,text=True,timeout=400)
            for frame in root.glob('*.rgba'):shutil.move(frame,out/frame.name)
            return name,r.returncode,r.stdout,r.stderr,time.monotonic()-t
    failed=0
    # Simulated clock: load on the host does not change a result.
    with ThreadPoolExecutor(max(1,min(6,(os.cpu_count() or 2)-1))) as pool:
        for name,rc,o,e,t in pool.map(one,names):
            print(o,end='')
            if rc:failed=1;print(f'{name}: exit {rc} after {t:.0f} s\n{e}')
            elif '-v' in os.environ.get('M11',''):print(f'  {name} {t:.0f} s')
    if failed:sys.exit(1)
    print(title,'PASS')

if __name__=='__main__':main()
