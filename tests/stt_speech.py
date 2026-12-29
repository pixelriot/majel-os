#!/usr/bin/env python3
"""Synthetic German speech for the M09 tests. No recordings.

Piper speaks each sentence with three voices whose datasets are CC0
(Thorsten medium and high, Kerstin). The result is resampled to the device's
48 kHz stereo, made 6 dB quieter, gets a little room noise and goes through
the same converter as on the device (audio/wav16.h). Output: <name>-<voice>.wav
16 kHz mono clips and sentences.json with the expected display text.

Where Piper reads a word wrongly, the spoken text uses a phonetic spelling:
"RAM" is read letter by letter as "R...", so it speaks "Ramm" like a person
would. The expected text stays the real spelling.
Usage: tests/stt_speech.py <out dir>
"""
import json,subprocess as sp,sys,wave
from pathlib import Path
import numpy as np

# name: (text for the speech synthesis, expected display text, command)
SENTENCES={
    'koeln':('Grüße aus Köln.','GRÜSSE AUS KÖLN',None),
    'ram':('Zeig mir den Ramm.','ZEIG MIR DEN RAM','VIEW 2 -1'),
    'orange':('Jetzt in Orange.','JETZT IN ORANGE','VIEW 0 1'),
    'cpu':('Zeig mir die CPU und den Akku.','ZEIG MIR DIE CPU UND DEN AKKU','VIEW 5 -1'),
    'dictation':('Heute ist das Wetter schön, und die Straße ist nass.',
                 'HEUTE IST DAS WETTER SCHÖN UND DIE STRASSE IST NASS',None),
    'question':('Wie spät ist es in Tokio?','WIE SPÄT IST ES IN TOKIO',None),
}
VOICES=('thorsten-medium','thorsten-high','kerstin-low')
ROOT=Path(__file__).resolve().parents[1]
PY=ROOT/'build/tts-venv/bin/python'

def main(out):
    out=Path(out);out.mkdir(parents=True,exist_ok=True)
    clip=ROOT/'build/stt-clip'
    sp.run(['cc','-O2','-Wall','-Werror',ROOT/'tests/stt_clip.c','-o',clip],check=True)
    rng=np.random.default_rng(9)
    for voice in VOICES:
        model=ROOT/f'build/stt/voice/de_DE-{voice}.onnx'
        for name,(text,_,_) in SENTENCES.items():
            raw=out/f'{name}-{voice}.22k.wav'
            sp.run([PY,'-m','piper','-m',model,'-f',raw,'--',text],check=True,capture_output=True)
            with wave.open(str(raw)) as w:
                rate=w.getframerate();x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(np.float64)
            n=int(len(x)*48000/rate)
            y=np.interp(np.arange(n)*rate/48000,np.arange(len(x)),x)
            # 150 ms lead and 300 ms tail like a cut clip, -50 dBFS noise, 6 dB quieter.
            y=np.concatenate([np.zeros(7200),y*.5,np.zeros(14400)])
            y+=rng.normal(0,100,len(y))
            s=np.clip(np.round(y),-32768,32767).astype('<i2')
            wav=sp.run([clip],input=np.repeat(s,2).tobytes(),capture_output=True,check=True).stdout
            (out/f'{name}-{voice}.wav').write_bytes(wav)
            raw.unlink()
    (out/'sentences.json').write_text(json.dumps({'voices':VOICES,'sentences':SENTENCES},ensure_ascii=False,indent=1))
    print('synthetic clips',len(SENTENCES)*len(VOICES),out)

if __name__=='__main__':main(sys.argv[1] if sys.argv[1:] else ROOT/'build/stt/speech')
