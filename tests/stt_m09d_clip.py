#!/usr/bin/env python3
"""M09d: a 10-second synthetic test clip from several complete (not cut)
sentences with pauses, for the address space and completeness checks.

Source: the clean clips of tests/stt_speech_m09b.py (Piper voices, CC0) for
the free sentences of the new set. The subset with the most speech that fits
into 10.0 s (the worker's WAV limit, 160000 samples) with 0.5 s pauses is
chosen in a fixed order (ties: fewer sentences, then earlier ids), the rest
is padded with silence to exactly 10.0 s. No sentence is shortened.
Output: build/stt-m09d/long10-<voice>.wav and .json (sentences, references,
SHA-256 of clip and sources).
"""
import hashlib,itertools,json,struct,sys
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT/'build/stt/speech-m09b'
OUT=ROOT/'build/stt-m09d'
RATE,MAX,PAUSE=16000,160000,8000

def pcm(path):
    d=path.read_bytes()
    assert d[:4]==b'RIFF' and d[8:12]==b'WAVE' and d[36:40]==b'data',path
    n=struct.unpack('<I',d[40:44])[0]
    return d[44:44+n]

def wav(data):
    return b'RIFF'+struct.pack('<I',36+len(data))+b'WAVEfmt '+struct.pack('<IHHIIHH',16,1,1,RATE,2*RATE,2,16)+\
           b'data'+struct.pack('<I',len(data))+data

def main():
    voice=sys.argv[1] if len(sys.argv)>1 else 'thorsten-high'
    spec=json.loads((ROOT/'tests/stt_sentences_m09b.json').read_text())['sentences']
    ids=[k for k,s in spec.items() if s['kind']=='free' and s['set']=='new']
    parts={k:pcm(SRC/f'{k}-{voice}-clean.wav') for k in ids}
    best=None
    for r in range(1,len(ids)+1):
        for combo in itertools.combinations(ids,r):
            n=sum(len(parts[k])//2 for k in combo)+PAUSE*(len(combo)-1)
            if n>MAX:continue
            rank=(sum(len(parts[k]) for k in combo),-len(combo))
            if best is None or rank>best[0]:best=(rank,combo)
    combo=best[1]
    data=(b'\0'*(2*PAUSE)).join(parts[k] for k in combo)
    data+=b'\0'*(2*MAX-len(data))
    OUT.mkdir(parents=True,exist_ok=True)
    out=OUT/f'long10-{voice}.wav'
    out.write_bytes(wav(data))
    meta={'file':out.name,'voice':voice,'seconds':len(data)/2/RATE,'speech_seconds':round(sum(len(parts[k]) for k in combo)/2/RATE,2),
          'pause_s':PAUSE/RATE,'sentences':list(combo),'ref':[spec[k]['ref'] for k in combo],
          'sources':{f'{k}-{voice}-clean.wav':hashlib.sha256((SRC/f'{k}-{voice}-clean.wav').read_bytes()).hexdigest() for k in combo},
          'sha256':hashlib.sha256(out.read_bytes()).hexdigest()}
    (OUT/f'long10-{voice}.json').write_text(json.dumps(meta,ensure_ascii=False,indent=1))
    print(f'{out.relative_to(ROOT)}: {meta["seconds"]} s, speech {meta["speech_seconds"]} s, sentences {", ".join(combo)}, '
          f'{out.stat().st_size} bytes, sha256 {meta["sha256"][:16]}…')

if __name__=='__main__':main()
