#!/usr/bin/env python3
"""Synthetic German speech for the M09b comparison. No recordings.

Sentences: tests/stt_sentences_m09b.json (fixed before measuring). Voices as in
M09 (Piper, CC0 datasets). Every clip goes through the device path: 48 kHz
stereo, audio/wav16.h conversion and normalisation (tests/stt_clip.c).

Conditions, all from the same synthesis:
  clean  as in M09: 150 ms lead, 300 ms tail, 6 dB quieter, -50 dBFS noise
  room   synthetic room: exponential reverb tail (RT60 about 0.4 s, early
         reflections), brown-ish noise and 50 Hz hum at 10 dB SNR
  cut    first 150 ms of speech missing, no lead (endpoint started late)
Output: build/stt/speech-m09b/<name>-<voice>-<condition>.wav, clips.json.
Usage: tests/stt_speech_m09b.py [out dir]
"""
import json,subprocess as sp,sys,wave
from pathlib import Path
import numpy as np

ROOT=Path(__file__).resolve().parents[1]
PY=ROOT/'build/tts-venv/bin/python'
VOICES=('thorsten-medium','thorsten-high','kerstin-low')
CONDITIONS=('clean','room','cut')

def synth(model,text,tmp):
    sp.run([PY,'-m','piper','-m',model,'-f',tmp,'--',text],check=True,capture_output=True)
    with wave.open(str(tmp)) as w:
        rate=w.getframerate();x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(np.float64)
    tmp.unlink()
    n=int(len(x)*48000/rate)
    return np.interp(np.arange(n)*rate/48000,np.arange(len(x)),x)

def speech_bounds(y):
    # First and last 10 ms frame above -40 dB of the clip peak.
    f=480;e=np.array([np.sqrt(np.mean(y[i:i+f]**2)) for i in range(0,len(y)-f,f)])
    on=np.nonzero(e>e.max()*0.01)[0]
    return on[0]*f,(on[-1]+1)*f

def room(y,rng):
    t=np.arange(int(0.45*48000))/48000
    ir=rng.normal(0,1,len(t))*np.exp(-6.9*t/0.4)*0.25      # RT60 0.4 s
    ir[0]=1.0
    for ms,g in ((7,.5),(13,.35),(23,.25)):ir[int(ms*48)]+=g  # early reflections
    wet=np.convolve(y,ir)[:len(y)+len(t)]
    wet*=np.sqrt(np.mean(y**2)/np.mean(wet**2))
    noise=np.cumsum(rng.normal(0,1,len(wet)));noise-=np.convolve(noise,np.ones(4800)/4800,'same')
    noise+=0.3*np.sin(2*np.pi*50*np.arange(len(wet))/48000)*np.std(noise)
    voiced=np.sqrt(np.mean(y[np.abs(y)>np.abs(y).max()*0.05]**2))
    noise*=voiced/np.sqrt(np.mean(noise**2))/10**(10/20)    # 10 dB SNR
    return wet+noise

def main(out):
    out=Path(out);out.mkdir(parents=True,exist_ok=True)
    spec=json.loads((ROOT/'tests/stt_sentences_m09b.json').read_text())
    clip=ROOT/'build/stt-clip'
    sp.run(['cc','-O2','-Wall','-Werror',ROOT/'tests/stt_clip.c','-o',clip],check=True)
    rng=np.random.default_rng(2026)
    clips=[]
    for voice in VOICES:
        model=ROOT/f'build/stt/voice/de_DE-{voice}.onnx'
        for name,s in spec['sentences'].items():
            y=synth(model,s['say'],out/'tmp.wav')*.5
            a,b=speech_bounds(y);y=y[a:b]
            for cond in CONDITIONS:
                if cond=='clean':z=np.concatenate([np.zeros(7200),y,np.zeros(14400)])
                elif cond=='room':z=np.concatenate([np.zeros(7200),room(y,rng),np.zeros(7200)])
                else:z=np.concatenate([y[7200:],np.zeros(14400)])
                z=z+rng.normal(0,100,len(z))
                s16=np.clip(np.round(z),-32768,32767).astype('<i2')
                wav=sp.run([clip],input=np.repeat(s16,2).tobytes(),capture_output=True,check=True).stdout
                f=f'{name}-{voice}-{cond}.wav'
                (out/f).write_bytes(wav)
                clips.append({'file':f,'sentence':name,'voice':voice,'condition':cond,'seconds':round((len(wav)-44)/32000,2)})
    (out/'clips.json').write_text(json.dumps({'sentences_sha256':__import__('hashlib').sha256((ROOT/'tests/stt_sentences_m09b.json').read_bytes()).hexdigest(),'clips':clips},indent=1))
    print('synthetic clips',len(clips),out)

if __name__=='__main__':main(sys.argv[1] if sys.argv[1:] else ROOT/'build/stt/speech-m09b')
