"""M07/M08 on ARM64: local wake word, listening states and earpiece playback.

Synthetic speech only (tests/speech_synth.py), no recordings, no device. A
pass shows the code paths and the detector on these signals. It does not
show that the word is recognised in a real voice or that the earpiece is
audible; both need a test on the device.
"""
import hashlib,struct,subprocess as sp,sys
from pathlib import Path
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parent))
from speech_synth import RATE,say,room,speaker,stereo

rng=np.random.default_rng(7)
records=[]
truth={}
def record(rid,x):
    data=stereo(x,rng)
    records.append(struct.pack('<II',rid,len(data)//4)+data)

# 0: teaching, three times "Computer" with pauses.
teach=[room(1.0,rng)]
for _ in range(3):
    teach+=[say('computer',rng,**speaker(rng)),room(1.0,rng)]
record(0,np.concatenate(teach+[room(1.0,rng)]))

def scenario(expect,*parts):
    """parts: arrays; a tuple ('word', array) marks a span to report."""
    rid=len(records)
    pos=RATE  # one second of room first
    spans={}
    xs=[room(1.0,rng)]
    for p in parts:
        if isinstance(p,tuple):
            spans[p[0]]=(pos,pos+len(p[1]))
            p=p[1]
        xs.append(p);pos+=len(p)
    xs.append(room(5.0,rng))
    record(rid,np.concatenate(xs))
    truth[rid]=(expect,spans)
v=lambda:speaker(rng)
# Fluent: "Computer, zeig mir den RAM" without a pause.
scenario('cmd',('wake',say('computer',rng,**(s:=v()))),('cmd',say('zeig mir den ram',rng,**s)))
# Word, pause of 1.5 s, then the instruction.
scenario('cmd',('wake',say('computer',rng,**(s:=v()))),room(1.5,rng),('cmd',say('zeig die cpu',rng,**s)))
# Activation without an instruction.
scenario('nocmd',('wake',say('computer',rng,**v())))
# Silence, a click of three 20 ms windows, foreign words, the word inside a sentence.
scenario('none')
click=np.zeros(int(RATE*.06));click[::2]=6000;click[1::2]=-6000
scenario('none',click)
for w in ('kompott','kassette','hallo majel','mama ruft','kopfhoerer','konfetti','zeig mir den ram'):
    scenario('none',say(w,rng,**v()))
s=v()
scenario('none',np.concatenate([say('mein',rng,**s),say('computer',rng,**s),say('ist kaputt',rng,**s)]))
# Two commands 3 s apart: the second is heard only after listening resumes.
s=v()
scenario('cmd2',('wake',say('computer',rng,**s)),('cmd',say('zeig die cpu',rng,**s)),room(3.0,rng),
         ('wake2',say('computer',rng,**s)),('cmd2',say('zeig mir den ram',rng,**s)))
# Quiet speaker, 12 dB lower, fluent.
s=v();s['level']/=4
scenario('cmd',('wake',say('computer',rng,**s)),('cmd',say('wie spaet ist es',rng,**s)))
# Quiet first sounds right after the word, fluent: a weak h, the silent
# closure of k. Quiet speaker with a pause.
s=v()
scenario('cmd',('wake',say('computer',rng,**s)),('cmd',say('hallo majel',rng,**s)))
s=v()
scenario('cmd',('wake',say('computer',rng,**s)),('cmd',say('kassette',rng,**s)))
s=v();s['level']/=4
scenario('cmd',('wake',say('computer',rng,**s)),room(0.6,rng),('cmd',say('mama ruft',rng,**s)))
# Last record: reply speech for the playback test, also a fluent command.
s=v()
scenario('cmd',('wake',say('computer',rng,**s)),('cmd',say('zeig mir den ram',rng,**s)))

lld=sp.run(['bash','-c','command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit'],
           capture_output=True,text=True).stdout.split('\n')[0]
sp.run(['clang','--target=aarch64-linux-gnu','-Os','-Wall','-Werror','-ffreestanding','-fno-stack-protector',
        '-static','-nostdlib','-fuse-ld='+lld,'tests/wake_local.c','-o','build/wake-local-test'],check=True)
res=sp.run(['qemu-aarch64-static','build/wake-local-test'],input=b''.join(records),capture_output=True,timeout=900)
lines=res.stdout.decode().splitlines()
print('\n'.join(lines))
assert res.returncode==0,res.returncode
frames=res.stderr
assert len(frames)==5*1440*2560*4,len(frames)
Path('build/wake-local.rgba').write_bytes(frames)
sp.run(['magick','-size','1440x2560','-depth','8','rgba:build/wake-local.rgba','-resize','310x','+append',
        'build/wake-local.png'],check=True)

taught=lines[0].split()
assert taught[0]=='TAUGHT' and all(25<=int(n)<=120 for n in taught[-3:]),taught
results={int(l.split()[1]):l.split()[2:] for l in lines if l.startswith('SCENARIO ')}
assert len(results)==len(truth),(len(results),len(truth))
HOP=480
bounds=[]
for rid,(expect,spans) in truth.items():
    r=results[rid]
    clips=int(r[r.index('END')+1])
    resumes=[int(r[i+1]) for i,t in enumerate(r) if t=='RESUME']
    cuts=[(int(r[i+1]),int(r[i+2]),int(r[i+4])) for i,t in enumerate(r) if t=='CMD']
    # The stream count restarts when the microphone reopens after a command.
    cuts=[(a+b,e+b,w+b) for (a,e,w),b in zip(cuts,[0]+resumes)]
    if expect=='none':
        assert 'HEARD' not in r and not clips,(rid,r)
        continue
    assert 'HEARD' in r,(rid,r)
    if expect=='nocmd':
        assert 'NOCMD' in r and not clips,(rid,r)
        continue
    want=2 if expect=='cmd2' else 1
    assert clips==want,(rid,r)
    for (start,end,word),(w,c) in zip(cuts,[('wake','cmd'),('wake2','cmd2')]):
        ws,we=spans[w];cs,ce=spans[c]
        # The detected end of the word lies after the real one, no more than
        # 25 ms into a fluent instruction. The clip starts at the detected end
        # at the earliest: nothing of the word. The first sound of the
        # instruction (45 ms or longer here) is kept but for at most 25 ms,
        # and all of the instruction is in the clip.
        assert we<=word<=we+int(.025*RATE) or (cs>we and we<=word<cs),(rid,word,we,cs)
        assert word<=start and we<=start<=cs+int(.025*RATE),(rid,start,word,we,cs)
        if cs>we:assert start<=cs,(rid,start,cs)
        assert ce<=end<=ce+int(.45*RATE),(rid,end,ce)
        assert end-start<=10*RATE
        bounds.append((rid,(word-we)/RATE*1000,(start-we)/RATE*1000,(start-cs)/RATE*1000))
print('Local wake word: fluent, pause, no command, silence, click, foreign words, word in a sentence PASS')
for rid,word,start,cmd in bounds:
    print('  record %2d: word end %+5.1f ms, clip start %+6.1f ms after the word, %+7.1f ms from the instruction'%(rid,word,start,cmd))
print('Command cut: room tone and word discarded, start of the instruction kept PASS')
print('Second command only after listening resumes, quiet speaker PASS')
digest=hashlib.sha256(frames).hexdigest()
print('Frames',digest)
