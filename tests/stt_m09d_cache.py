#!/usr/bin/env python3
"""M09d: cache keys and time limits of tests/stt_bench.py, with a fake worker
(shell script with the worker contract) on two synthetic clips, so no
inference runs. Each step runs the bench as its own process:

  1 first run                          all clips measured
  2 same inputs                        all clips from the cache
  3 worker changed                     all measured again
  4 one clip changed                   only that clip measured again
  5 other thread count                 all measured again
  6 other scoring version              all measured again
  7 other architecture                 all measured again
  8 worker hangs, --timeout 2          row records the timeout, process group
                                       killed, next run measures it again
  9 M09b reference files               byte-identical before and after
"""
import hashlib,json,os,shutil,subprocess as sp,sys,time
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/stt-m09d/cache-test'
CLIPS=['ram-thorsten-high-clean.wav','koeln-thorsten-high-clean.wav']
REFERENCE=[ROOT/f'build/stt-bench-{t}.jsonl' for t in ('host','arm','timing')]

def fake(path,text,hang=False):
    body=('echo $$ > "${0%/*}/pid"\nexec /bin/sleep 30\n' if hang else
          f'while IFS= read -r line; do :; done\necho "STT TIME 1 2"\necho "AI HEARD {text}"\necho "AI TEXT {text}"\n')
    path.write_text('#!/bin/sh\n'+body);path.chmod(0o755)

def bench(*extra,score=None):
    code=('import sys;sys.path.insert(0,sys.argv[1]);import stt_bench as b;'
          +(f'b.SCORE_VERSION={score};' if score else '')+'b.main(sys.argv[2:])')
    p=sp.run([sys.executable,'-c',code,str(ROOT/'tests'),'--engines','parakeet','--voices','thorsten-high',
              '--conditions','clean','--sentences','ram,koeln','--clips',str(WORK/'clips'),'--out',str(WORK/'out'),
              '--binary',f'parakeet={WORK/"worker"}',*extra],capture_output=True,text=True)
    if p.returncode:print(p.stdout,p.stderr);raise SystemExit('bench failed')
    tag=next((extra[i+1] for i,a in enumerate(extra) if a=='--tag'),None) or \
        next((extra[i+1] for i,a in enumerate(extra) if a=='--arch'),'host')
    r=json.loads((WORK/'out'/f'bench-{tag}.json').read_text())
    return r['new'],r['cached'],r['rows']

def main():
    before=[hashlib.sha256(p.read_bytes()).hexdigest() if p.exists() else None for p in REFERENCE]
    shutil.rmtree(WORK,ignore_errors=True)
    (WORK/'clips').mkdir(parents=True)
    src=ROOT/'build/stt/speech-m09b'
    meta=json.loads((src/'clips.json').read_text())
    meta['clips']=[c for c in meta['clips'] if c['file'] in CLIPS]
    (WORK/'clips/clips.json').write_text(json.dumps(meta))
    for f in CLIPS:shutil.copy(src/f,WORK/'clips'/f)
    fake(WORK/'worker','ZEIG MIR DEN RAM.')
    checks=[]
    def check(name,got,want):
        ok=got==want;checks.append(ok)
        print(f'{name:38} new/cached {got} expected {want} {"PASS" if ok else "FAIL"}')
    check('1 first run',bench()[:2],(2,0))
    check('2 same inputs',bench()[:2],(0,2))
    fake(WORK/'worker','ZEIG MIR DEN RAM!')
    check('3 worker changed',bench()[:2],(2,0))
    check('  worker changed, again',bench()[:2],(0,2))
    clip=WORK/'clips'/CLIPS[1]
    data=bytearray(clip.read_bytes());data[-1]^=1;clip.write_bytes(data)
    check('4 one clip changed',bench()[:2],(1,1))
    check('5 other thread count',bench('--threads','2')[:2],(2,0))
    check('6 other scoring version',bench(score=99)[:2],(2,0))
    check('7 other architecture (arm)',bench('--arch','arm','--binary',f'whisper={WORK/"worker"}')[:2],(2,0))
    fake(WORK/'worker','',hang=True)
    t=time.monotonic()
    new,cached,rows=bench('--timeout','2','--tag','timeout')
    secs=time.monotonic()-t
    errors=[r.get('error','') for r in rows]
    pid=int((WORK/'pid').read_text())
    alive=Path(f'/proc/{pid}').exists()
    ok=new==2 and all(e.startswith('timeout after 2') for e in errors) and all(r['rc'] is None for r in rows) \
       and not alive and secs<60
    checks.append(ok)
    print(f'{"8 worker hangs, --timeout 2":38} rows {errors[0]!r}, worker alive {alive}, {secs:.0f} s {"PASS" if ok else "FAIL"}')
    check('  timeout rows are measured again',bench('--timeout','2','--tag','timeout')[:2],(2,0))
    after=[hashlib.sha256(p.read_bytes()).hexdigest() if p.exists() else None for p in REFERENCE]
    ok=before==after;checks.append(ok)
    print(f'{"9 M09b reference files unchanged":38} {sum(b is not None for b in before)} files {"PASS" if ok else "FAIL"}')
    print('Bench cache keys and time limits '+('PASS' if all(checks) else 'FAIL'))
    sys.exit(0 if all(checks) else 1)

if __name__=='__main__':main()
