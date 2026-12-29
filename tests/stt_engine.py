#!/usr/bin/env python3
"""M09: real inference with the ARM64 worker under QEMU. No device, no network.

Synthetic German speech (tests/stt_speech.py) goes through the real worker
(build/stt/majel-stt) exactly as the service feeds it: one WAV on stdin, model
path and thread count as arguments, empty environment. The display form is
checked word by word and run through the real command parser. Also: silence,
noise, too short, malformed and oversized input. QEMU times are emulation
times, not device times.

  python3 tests/stt_engine.py          ARM64 worker under QEMU, pinned model
  python3 tests/stt_engine.py --x86    same source built for the host (quick check)
"""
import json,os,re,subprocess as sp,sys,time
from pathlib import Path
import numpy as np

ROOT=Path(__file__).resolve().parents[1]
ENGINE=ROOT/'build/stt/majel-stt'
MODEL=ROOT/'build/stt/ggml-base-q5_1.bin'
SPEECH=ROOT/'build/stt/speech'
# Expected display text and command per clip come from tests/stt_speech.py.
TOKYO={'TOKYO':'TOKIO'}
def words(text):
    text=text.replace('ß','SS').replace('ẞ','SS')
    return [TOKYO.get(w,w) for w in re.findall(r'[A-ZÄÖÜ0-9]+',text.upper())]

def wer(ref,hyp):
    r,h=words(ref),words(hyp)
    d=list(range(len(h)+1))
    for i in range(1,len(r)+1):
        prev,d[0]=d[0],i
        for j in range(1,len(h)+1):
            prev,d[j]=d[j],min(d[j]+1,d[j-1]+1,prev+(r[i-1]!=h[j-1]))
    return d[len(h)]/max(1,len(r))

def run(model,wav,threads='4',engine=None):
    t=time.monotonic()
    p=sp.run([*(engine or [str(ENGINE)]),str(model),threads],input=wav,capture_output=True,env={},timeout=900)
    lines=dict(l.split(' ',2)[1:] if l.startswith('AI ') else ('TIME',l[9:]) for l in p.stdout.decode().splitlines() if l)
    return p.returncode,lines,time.monotonic()-t

def command(text,current=0):
    return sp.run([str(ROOT/'build/stt-command'),text,str(current)],capture_output=True,text=True,check=True).stdout.strip()

def wav16(samples):
    s=np.asarray(samples,'<i2').tobytes()
    import struct
    return (b'RIFF'+struct.pack('<I',36+len(s))+b'WAVEfmt '+struct.pack('<IHHIIHH',16,1,1,16000,32000,2,16)+
            b'data'+struct.pack('<I',len(s))+s)

def main():
    if not ENGINE.exists() or not MODEL.exists():
        sys.exit('FEHLT: build/stt/majel-stt oder das Modell. Erst bash stt/build.sh und bash stt/fetch.sh ausführen.')
    if not (SPEECH/'sentences.json').exists():
        sp.run([sys.executable,str(ROOT/'tests/stt_speech.py'),str(SPEECH)],check=True)
    spec=json.loads((SPEECH/'sentences.json').read_text())
    sp.run(['cc','-Wall','-Werror',str(ROOT/'tests/stt_command.c'),'-o',str(ROOT/'build/stt-command')],check=True)
    engine=[str(ENGINE)] if '--x86' not in sys.argv else [str(ROOT/'build/stt/x86/majel-stt-x86')]
    rows=[];commands=errors=0;dictation=[]
    for voice in spec['voices']:
        for name,(_,ref,cmd) in spec['sentences'].items():
            rc,lines,secs=run(MODEL,(SPEECH/f'{name}-{voice}.wav').read_bytes(),engine=engine)
            text=lines.get('TEXT','')
            e=wer(ref,text) if rc==0 else 1.0
            found=command(text,2 if name=='orange' else 0) if rc==0 else '-'
            ok=found==cmd if cmd else e==0
            rows.append(dict(voice=voice,clip=name,rc=rc,wer=e,command=found,ok=ok,emulated_s=round(secs,1),
                             time_ms=lines.get('TIME',''),text=text))
            print(f'{voice:16} {name:10} rc={rc} wer={e:.2f} {found:10} {"OK " if ok else "ERR"} '
                  f'qemu={secs:5.1f}s load/infer(ms)={lines.get("TIME","-"):>11}  {text}',flush=True)
            if cmd:
                commands+=1;errors+=found!=cmd
            else:dictation.append(e)
    mean=sum(dictation)/len(dictation)
    free=[r['wer'] for r in rows if r['clip']=='dictation']
    print(f'commands {commands-errors}/{commands} correct, free text mean WER {mean:.3f}, '
          f'dictation WER {sum(free)/len(free):.3f}')
    (ROOT/'build/stt-engine.json').write_text(json.dumps(rows,ensure_ascii=False,indent=1))
    # Criteria: every clip transcribed with exit 0; the demo command (RAM)
    # with every voice; no transcript ever becomes a wrong command; at most
    # one missed command; dictation WER at most 0.15; umlauts and ß arrive as
    # UTF-8. "Köln" itself is reported, not required.
    assert all(r['rc']==0 for r in rows),[r for r in rows if r['rc']]
    assert all(r['ok'] for r in rows if r['clip']=='ram'),'RAM command'
    assert not [r for r in rows if r['command'] not in ('TEXT',None) and spec['sentences'][r['clip']][2]!=r['command']]
    assert errors<=1,errors
    assert sum(free)/len(free)<=0.15,free
    assert any('Ü' in r['text'] for r in rows if r['clip']=='koeln')
    assert any('ß' in r['text'] for r in rows if r['clip']=='dictation')
    for r in rows:
        if r['clip']=='koeln':print(f'  Köln ({r["voice"]}): {r["text"]}')
    print(f'Real inference: RAM with every voice, {commands-errors}/{commands} commands, no wrong command, dictation, umlauts PASS')
    # Edge cases: no speech, noise, too short, malformed, oversized.
    rng=np.random.default_rng(3)
    rc,lines,_=run(MODEL,wav16(np.zeros(32000)),engine=engine)
    assert rc==25,(rc,lines)
    rc,lines,_=run(MODEL,wav16(np.zeros(800)),engine=engine)
    assert rc==25,(rc,lines)
    noise=run(MODEL,wav16(rng.normal(0,300,48000).astype(int)),engine=engine)
    assert noise[0] in (0,25),noise
    good=(SPEECH/'ram-thorsten-medium.wav').read_bytes()
    assert run(MODEL,good[:-1],engine=engine)[0]==26
    assert run(MODEL,b'RIFX'+good[4:],engine=engine)[0]==26
    assert run(MODEL,good[:44]+bytes(320001),engine=engine)[0]==26
    assert run(Path('/nonexistent'),good,engine=engine)[0]==23
    print(f'Silence and short clip: no transcript, noise rc={noise[0]} {noise[1].get("TEXT","")!r}, '
          'malformed, oversized and missing model refused PASS')

if __name__=='__main__':main()
