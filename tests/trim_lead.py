#!/usr/bin/env python3
"""Does voice_trim() ignore the switch-on sound of the microphone and nothing else?

Synthetic sentences (build/m12/clips) after a modelled switch-on sound: noise or hum
that fades like the levels measured on the Galaxy (69 to 90 at 100 ms, 16 to 18 after
160 to 200 ms, above 6 at 260 ms). Real detector and real voice_trim(), under ASan.
  pause   speech begins 0 to 3 s after the microphone opens
  word    a first word alone at 0 to 600 ms, a pause, then the sentence
  soft    M12.1: a whole soft phrase, 650 ms pause, then a loud one, without the
          switch-on sound; one such case found in review is among them
  end     a loud phrase, a short pause, then a soft one before the closing pause
Above the floor TRIM_ROOM_MAX nothing may be left out at all. Below it a soft phrase
may only be lost if it is weaker than the noise of the room.
Speech that begins 60 ms or later may never be cut. A single syllable right when the
microphone opens, followed by a pause, cannot be told from the sound: counted, at most
1 %. Host only, several processes, about 20 seconds.
"""
import struct,subprocess as sp,sys,tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
ROOT=Path(__file__).resolve().parents[1];R=48000
ROOM_MAX=4                                                                # TRIM_ROOM_MAX
def s16(y):return np.clip(np.round(y[:R*10]),-32768,32767).astype('<i2')
def wav(p):
    x=np.frombuffer(p.read_bytes()[44:],'<i2').astype(float)
    return np.interp(np.arange(len(x)*3)/3,np.arange(len(x)),x)
def bounds(x):
    w=np.abs(x[:len(x)//960*960]).reshape(-1,960).mean(1);on=np.flatnonzero(w>max(w.max()*.02,130))
    return on[0]*960,(on[-1]+1)*960
def switch_on(rng,kind,size):
    t=np.arange(int(R*.9))/R
    tone=rng.normal(0,1,len(t)) if kind=='noise' else np.sin(2*np.pi*rng.uniform(150,400)*t)*1.27*.8
    return tone*size*1.25*np.exp(-(t-.1)/.07)*(t>.0)*np.minimum(1,t/.01)
def soft_cases():
    """(kind, name, begin, end of the soft phrase, noise, soft peak, samples)"""
    def cut(name,voice):                                                  # as found in review
        x=wav(ROOT/f'build/m12/clips/{name}-{voice}-clean.full.wav')
        i=np.flatnonzero(np.abs(x)>np.abs(x).max()*.04);return x[i[0]:i[-1]+1]/np.abs(x).max()
    out=[]
    for voice in ('thorsten-high','kerstin-low'):
        a,b=cut('pause',voice),cut('start',voice)
        for noise in (1,2,4,6,9,15,30,60,120):
            for peak in (30,60,100,150,300,600,1200):
                parts=[np.zeros(R//2),a*peak,np.zeros(int(.65*R)),b*6000,np.zeros(R*2)]
                y=np.concatenate(parts)+np.random.default_rng(42).normal(0,noise,sum(map(len,parts)))
                out.append(('soft',voice,R//2,R//2+len(a),noise,peak,s16(y)))
                tail=a[:int(.5*R)];parts=[np.zeros(R),b*6000,np.zeros(int(.35*R)),tail*peak,np.zeros(R*2)]
                y=np.concatenate(parts)+np.random.default_rng(42).normal(0,noise,sum(map(len,parts)))
                at=R+len(b)+int(.35*R);out.append(('end',voice,at,at+len(tail),noise,peak,s16(y)))
    return out
def check_soft(cases,lines):
    lost=[];trimmed=room=0
    for (kind,voice,begin,end,noise,peak,y),line in zip(cases,lines):
        stop,start,length,*lead=map(int,line.split());assert stop>0
        if lead[0]>ROOM_MAX:room+=1;assert (start,length)==(0,stop),(voice,noise,peak,line)
        elif length<stop:trimmed+=1
        # What the detector itself no longer recorded is not lost by trimming.
        if start>begin or start+length<min(end,stop):lost.append((kind,voice,noise,peak,begin//48,end//48,start//48,(start+length)//48))
        if (kind,voice,noise,peak)==('soft','thorsten-high',120,300):assert (start,length)==(0,stop),line
    print(f'{len(cases)} soft beginnings and endings: {room} in a louder room all kept, {trimmed} trimmed, soft speech cut in {len(lost)}')
    for l in lost:print('  SOFT CUT',l)
    return all(l[3]<=30 and l[2]>=4 for l in lost)
def main():
    rng=np.random.default_rng(221)
    clips=sorted((ROOT/'build/m12/clips').glob('*clean.full.wav'));assert clips
    cases=[]
    for p in clips:
        x=wav(p);a,b=bounds(x);x=x[a:b];x/=np.abs(x).max()
        level=np.abs(x[:len(x)//960*960]).reshape(-1,960).mean(1)
        loud=int(np.flatnonzero(level>level.max()*.4)[0])                  # inside the first real syllable
        word=next((i for i in range(loud,len(level)) if level[i]<level.max()*.1),loud+15)*960
        for kind in ('noise','hum')*3:
            for peak in (1500,6000):                                 # soft and normal voice
                for floor in (1,3,7,12):
                    size=rng.uniform(65,95)
                    def room(n):
                        y=rng.normal(0,floor*1.25,n);s=switch_on(rng,kind,size)[:n];y[:len(s)]+=s;return y
                    at=int(rng.choice([0,.1,.2,.3,.44,.6,.8,1.2,2,3])*R)
                    y=room(at+len(x)+int(1.5*R));y[at:at+len(x)]+=x*peak;cases.append(('pause',at,s16(y),floor))
                    at=int(rng.uniform(0,.6)*R);later=at+word+int(rng.choice([.45,.6,.8])*R)
                    y=room(later+len(x)+int(1.5*R));y[at:at+word]+=x[:word]*peak;y[later:later+len(x)]+=x*peak;cases.append(('word',at,s16(y),floor))
    with tempfile.TemporaryDirectory() as t:
        exe=Path(t)/'t'
        sp.run(['cc','-O1','-g','-Wall','-Werror','-Wno-unused-function','-fsanitize=address,undefined','-fno-sanitize-recover',ROOT/'tests/trim_lead.c','-o',exe],check=True)
        def run(part):
            data=b''.join(struct.pack('<i',len(y))+y.tobytes() for y in part)
            return sp.run([exe],input=data,capture_output=True,check=True).stdout.decode().splitlines()
        soft=soft_cases();every=[c[2] for c in cases]+[c[-1] for c in soft];step=len(every)//4+1
        with ThreadPoolExecutor(4) as pool:out=[l for part in pool.map(run,[every[i:i+step] for i in range(0,len(every),step)]) for l in part]
    assert len(out)==len(every)
    kept=check_soft(soft,out[len(cases):]);out=out[:len(cases)]
    bad=[];used=waited=0;margins=[];missed=0;early=[]
    for (kind,at,y,floor),line in zip(cases,out):
        end,start,length,*lead=map(int,line.split())
        if end<=0:missed+=1;continue
        if start:margins.append((at-start)/48)
        if start>at:bad.append((kind,at/48,start/48,lead))
        early.append(lead[1])
        if lead[0]>ROOM_MAX:assert not start and length==end
        elif kind=='pause' and at>=1.2*R:waited+=1;used+=start>0
    print(f'{len(cases)} clips, {missed} without detected speech, switch-on level {min(early)} to {max(early)}')
    print(f'silence at the beginning left out in {used} of {waited} clips with 1.2 s or more of it in a quiet room')
    print(f'smallest distance between cut and speech {min(margins):.0f} ms, speech cut in {len(bad)} clips')
    early_words=sum(k=='word' and at<.06*R for k,at,_,_ in cases);late=[b for b in bad if b[1]>=60]
    print(f'of these in the first 60 ms, alone before a pause: {len(bad)-len(late)} of {early_words}, later: {len(late)}')
    for b in bad[:12]:print('  CUT',b)
    if not kept or late or len(bad)>len(cases)*.01 or used<waited*.95:sys.exit(1)
    print('Switch-on sound ignored, no beginning after 60 ms lost PASS')
main()
