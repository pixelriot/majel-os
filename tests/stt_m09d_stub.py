#!/usr/bin/env python3
"""M09d: stt/parakeet.c against a synthetic transcribe.cpp stub
(tests/stt_m09d_stub.c). Checks exit code, stdout and the number of decode
calls for every status, without model or recorded audio:

  repetition / truncated / flagged  exit 27, stdout empty (no STT TIME,
                                    AI HEARD or AI TEXT), reason on stderr
  ok / lang-ok                      exit 0, STT TIME, AI HEARD, AI TEXT
  empty / notes                     exit 25, stdout empty
  oom                               exit 27, stdout empty
  missing model                     exit 23
  silence (ok model)                exit 25 before any decode
  broken WAV                        exit 26
Input is generated here: a 440 Hz tone (passes the -40 dBFS gate) and silence.
--real additionally runs the real host build (build/stt/parakeet/
majel-parakeet-x86) on silence and on the synthetic M09 RAM clip.
"""
import math,struct,subprocess as sp,sys
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'build/stt-m09d'
INC=ROOT/'build/stt/tsrc/host/src/include'

def wav(samples):
    data=struct.pack(f'<{len(samples)}h',*samples)
    return b'RIFF'+struct.pack('<I',36+len(data))+b'WAVEfmt '+struct.pack('<IHHIIHH',16,1,1,16000,32000,2,16)+\
           b'data'+struct.pack('<I',len(data))+data
TONE=wav([int(8000*math.sin(2*math.pi*440*i/16000)) for i in range(16000)])
SILENCE=wav([0]*16000)

def run(binary,model,data):
    p=sp.run([str(binary),str(model),'2'],input=data,capture_output=True,env={},timeout=120)
    return p.returncode,p.stdout.decode('utf-8','replace'),p.stderr.decode('utf-8','replace')

def main():
    OUT.mkdir(parents=True,exist_ok=True)
    if not (INC/'transcribe.h').exists():sys.exit(f'FEHLT: {INC}/transcribe.h (bash stt/build-parakeet.sh --host)')
    stub=OUT/'parakeet-stub'
    sp.run(['cc','-O2','-Wall','-Werror',f'-I{INC}',str(ROOT/'stt/parakeet.c'),str(ROOT/'tests/stt_m09d_stub.c'),
            '-o',str(stub)],check=True)
    cases=[  # scenario, input, exit, decode calls, stdout lines, stderr reason
        ('ok',TONE,0,1,['STT TIME ','AI HEARD Zeig mir den RAM.','AI TEXT ZEIG MIR DEN RAM.'],None),
        ('lang-ok',TONE,0,2,['STT TIME ','AI HEARD Zeig mir den RAM.','AI TEXT ZEIG MIR DEN RAM.'],None),
        ('repetition',TONE,27,1,[],'STT INCOMPLETE REPETITION'),
        ('truncated',TONE,27,1,[],'STT INCOMPLETE TRUNCATED'),
        ('flagged',TONE,27,1,[],'STT INCOMPLETE TRUNCATED'),
        ('lang-repetition',TONE,27,2,[],'STT INCOMPLETE REPETITION'),
        ('empty',TONE,25,1,[],None),
        ('notes',TONE,25,1,[],None),
        ('oom',TONE,27,1,[],None),
        ('missing',TONE,23,0,[],None),
        ('ok',SILENCE,25,0,[],None),
        ('ok',b'RIFF'+b'\0'*40,26,0,[],None),
    ]
    fails=0
    for scenario,data,want_rc,want_runs,want_lines,reason in cases:
        rc,out,err=run(stub,scenario,data)
        lines=out.splitlines()
        runs=err.count('STUB RUN ')
        ok=rc==want_rc and runs==want_runs and len(lines)==len(want_lines) and \
           all(l.startswith(w) for l,w in zip(lines,want_lines)) and (reason is None or reason in err) and \
           (reason is not None or 'INCOMPLETE' not in err)
        if scenario=='lang-ok':ok=ok and 'STUB RUN de' in err and 'STUB RUN (none)' in err
        label='silence' if data is SILENCE else 'broken wav' if data is not TONE else 'tone'
        print(f'{scenario:16} {label:10} exit {rc:3} decodes {runs} stdout {len(lines)} lines '
              f'{"PASS" if ok else "FAIL"}{"  "+err.strip().splitlines()[-1] if reason and err.strip() else ""}')
        fails+=not ok
    if '--old' in sys.argv:   # the M09b worker, kept for the record: shows the defect this test catches
        sp.run(['cc','-O2','-Wall','-Werror',f'-I{INC}',str(ROOT/'build/m09d-orig/stt/parakeet.c'),
                str(ROOT/'tests/stt_m09d_stub.c'),f'-I{ROOT}/stt','-o',str(OUT/'parakeet-stub-m09b')],check=True)
        for scenario in ('repetition','flagged'):
            rc,out,_=run(OUT/'parakeet-stub-m09b',scenario,TONE)
            print(f'M09b worker      {scenario:10} exit {rc:3} stdout {out.strip().splitlines()[-1] if out.strip() else "(empty)"}'
                  f'  (defect {"present" if rc==0 and out else "absent"})')
    if '--real' in sys.argv:
        binary=ROOT/'build/stt/parakeet/majel-parakeet-x86'
        model=ROOT/'build/stt/parakeet/parakeet-tdt-0.6b-v3-Q4_K_M.gguf'
        clip=ROOT/'build/stt/speech/ram-thorsten-medium.wav'
        for label,data,want in (('silence',SILENCE,25),('ram clip',clip.read_bytes(),0)):
            rc,out,err=run(binary,model,data)
            ok=rc==want and ((want==0 and 'AI TEXT ' in out) or (want!=0 and not out))
            print(f'real worker      {label:10} exit {rc:3} {"PASS" if ok else "FAIL"}  {out.strip().splitlines()[-1] if out.strip() else ""}')
            fails+=not ok
    print('Parakeet worker status handling (incomplete output never shown) '+('PASS' if not fails else f'FAIL ({fails})'))
    sys.exit(1 if fails else 0)

if __name__=='__main__':main()
