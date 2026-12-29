#!/usr/bin/env python3
"""M12: Parakeet with 2, 4 and 6 threads, with and without the silence.

Host measurements only (x86 build of the same worker sources). They show
which way a change goes and that no word gets lost. They prove NO speed on
the Galaxy: that needs ./lab.py stt-compare there.

  clips   synthesize tests/m12_sentences.json (three Piper voices, quiet room
          and 10 dB noise), 0.8 s before and 1.5 s after the speech, cut by
          the real capture code (tests/m12_clip.c)
  text    every clip, whole and trimmed, 4 threads: word errors, omissions,
          negations. Two workers at a time, times are not recorded.
  time    fresh processes one after another, never cached: 5 rounds of
          2 clips per length for each variant in rotating order
Results: build/m12/bench-text.json, bench-time.json, bench.md. A run replaces
its own results as a whole.
"""
import json,os,re,statistics,subprocess as sp,sys,threading,time,wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parent))
from stt_bench import distance,engine_cmd,sha256,words
from stt_speech_m09b import room,speech_bounds,synth

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'build/m12';CLIPS=OUT/'clips'
SPEC=ROOT/'tests/m12_sentences.json'
VOICES=('thorsten-medium','thorsten-high','kerstin-low')
CONDITIONS=('clean','room')
VARIANTS=[(t,cut) for cut in ('full','trim') for t in (4,2,6)]
ROUNDS=5
TIMED={'short':('nicht-thorsten-high-clean','ram-kerstin-low-clean'),'long':('termin-thorsten-high-clean','groesser-kerstin-low-clean')}
NEGATIONS={'NICHT','NICHTS','KEIN','KEINE','KEINEN','OHNE','NIE'}
spec=json.loads(SPEC.read_text())
def sentences():return [(length,name,refs) for length in ('short','long') for name,refs in spec[length].items()]

def synthesis():
    CLIPS.mkdir(parents=True,exist_ok=True)
    for old in CLIPS.glob('*'):old.unlink()
    def one(job):
        voice,(length,name,refs)=job
        y=synth(ROOT/f'build/stt/voice/de_DE-{voice}.onnx',refs[0],CLIPS/f'{voice}-{name}.tmp')*.5
        a,b=speech_bounds(y);y=y[a:b]
        rng=np.random.default_rng(int(sha(voice+name),16)%2**32)
        for condition in CONDITIONS:
            lead,tail=np.zeros(38400),np.zeros(72000)
            if condition=='clean':z=np.concatenate([lead,y,tail])
            else:
                z=room(np.concatenate([lead,y,tail]),rng)
            z=z+rng.normal(0,100,len(z))
            s16=np.clip(np.round(z),-32768,32767).astype('<i2')
            (CLIPS/f'{name}-{voice}-{condition}.raw').write_bytes(np.repeat(s16,2).tobytes())
    with ThreadPoolExecutor(4) as pool:list(pool.map(one,[(v,s) for v in VOICES for s in sentences()]))

def clips():
    import m11_flow
    if not list(CLIPS.glob('*.raw')):synthesis()
    m11_flow.compile_arm(OUT/'clip',[],['tests/m12_clip.c','tests/m11_render.c'])
    args=[]
    for raw in sorted(CLIPS.glob('*.raw')):args+=[raw,raw.with_suffix('.full.wav'),raw.with_suffix('.trim.wav')]
    out=sp.run(['qemu-aarch64-static','-L',ROOT/'build/wpa',OUT/'clip',*args],capture_output=True,text=True,check=True).stdout
    table={}
    for line in out.splitlines():
        kind,path,*rest=line.split()
        if kind!='CLIP':print('no clip:',line);continue
        ms,pause,trimmed,cut=map(int,rest)
        table[Path(path).name[:-4]]={'ms':ms,'pause_ms':pause,'trimmed_ms':trimmed,'cut':cut}
    for raw in CLIPS.glob('*.raw'):raw.unlink()
    (OUT/'clips.json').write_text(json.dumps({'sentences_sha256':sha256(SPEC),'clips':table},indent=1))
    expected=len(sentences())*len(VOICES)*len(CONDITIONS)*2
    print(f'{len(table)} of {expected} clips');assert len(table)==expected

def sha(text):
    import hashlib
    return hashlib.sha256(text.encode()).hexdigest()

def run(clip,threads,memory=False):
    data=(CLIPS/f'{clip}.wav').read_bytes()
    t=time.monotonic()
    p=sp.Popen([*engine_cmd('host','parakeet'),str(threads)],stdin=sp.PIPE,stdout=sp.PIPE,stderr=sp.DEVNULL,env={})
    peak=[0]
    def watch():
        while p.poll() is None:
            try:s=Path(f'/proc/{p.pid}/status').read_text()
            except OSError:break
            m=re.search(r'VmHWM:\s+(\d+)',s)
            if m:peak[0]=max(peak[0],int(m[1]))
            time.sleep(.02)
    if memory:w=threading.Thread(target=watch);w.start()
    out,_=p.communicate(data,timeout=120)
    wall=(time.monotonic()-t)*1000
    if memory:w.join()
    out=out.decode()
    m=re.search(r'STT TIME (\d+) (\d+)',out);text=re.search(r'^AI TEXT (.*)$',out,re.M)
    return {'code':p.returncode,'wall_ms':round(wall),'load_ms':int(m[1]) if m else None,'infer_ms':int(m[2]) if m else None,
            'rss_kb':peak[0] or None,'text':text[1] if text else ''}

def omissions(ref,hyp):
    """Deletions in the cheapest alignment."""
    n,m=len(ref),len(hyp);d=[[0]*(m+1) for _ in range(n+1)]
    for i in range(n+1):d[i][0]=(i,i)
    for j in range(m+1):d[0][j]=(j,0)
    for i in range(1,n+1):
        for j in range(1,m+1):
            d[i][j]=min((d[i-1][j-1][0]+(ref[i-1]!=hyp[j-1]),d[i-1][j-1][1]),(d[i-1][j][0]+1,d[i-1][j][1]+1),(d[i][j-1][0]+1,d[i][j-1][1]))
    return d[n][m][1]
def judge(refs,text):
    hyp=words(text);ref=min((words(r) for r in refs),key=lambda r:distance(r,hyp))
    neg=lambda w:sorted(x for x in w if x in NEGATIONS)
    return {'words':len(ref),'errors':distance(ref,hyp),'omitted':omissions(ref,hyp),'negation_wrong':neg(ref)!=neg(hyp),'has_negation':bool(neg(ref))}

def text():
    jobs=[(length,name,refs,v,c,cut) for length,name,refs in sentences() for v in VOICES for c in CONDITIONS for cut in ('full','trim')]
    def one(job):
        length,name,refs,v,c,cut=job
        r=run(f'{name}-{v}-{c}.{cut}',4)
        return {'length':length,'sentence':name,'voice':v,'condition':c,'cut':cut,'code':r['code'],'text':r['text'],**judge(refs,r['text'])}
    with ThreadPoolExecutor(2) as pool:rows=list(pool.map(one,jobs))
    (OUT/'bench-text.json').write_text(json.dumps(rows,indent=1,ensure_ascii=False))

def timed():
    rows=[]
    run(TIMED['short'][0]+'.full',4)                        # page cache, discarded
    for r in range(ROUNDS):
        order=VARIANTS[r%len(VARIANTS):]+VARIANTS[:r%len(VARIANTS)]
        for length,names in TIMED.items():
            for clip in names:
                for threads,cut in order:
                    rows.append({'round':r,'length':length,'clip':clip,'threads':threads,'cut':cut,'load1':round(os.getloadavg()[0],2),
                                 **run(f'{clip}.{cut}',threads,True)})
    (OUT/'bench-time.json').write_text(json.dumps(rows,indent=1,ensure_ascii=False))

def report():
    rows=json.loads((OUT/'bench-text.json').read_text());out=['### Host: Texte, 4 Threads','',
        '| Länge | Bedingung | Clip | Clips | Wörter | Wortfehler | Auslassungen | Verneinung falsch | Fehlerstatus |','|---|---|---|---|---|---|---|---|---|']
    for length in ('short','long'):
        for c in CONDITIONS:
            for cut in ('full','trim'):
                p=[r for r in rows if (r['length'],r['condition'],r['cut'])==(length,c,cut)]
                neg=[r for r in p if r['has_negation']]
                out.append(f"| {length} | {c} | {cut} | {len(p)} | {sum(r['words'] for r in p)} | {sum(r['errors'] for r in p)} ({100*sum(r['errors'] for r in p)/sum(r['words'] for r in p):.1f} %) | "
                           f"{sum(r['omitted'] for r in p)} | {sum(r['negation_wrong'] for r in p)} (von {len(neg)} mit Verneinung) | {sum(r['code']!=0 for r in p)} |")
    by={(r['sentence'],r['voice'],r['condition'],r['cut']):r for r in rows}
    worse=[k[:3] for k,r in by.items() if k[3]=='trim' and r['errors']>by[(*k[:3],'full')]['errors']]
    better=[k[:3] for k,r in by.items() if k[3]=='trim' and r['errors']<by[(*k[:3],'full')]['errors']]
    other=sum(r['text']!=by[(*k[:3],'full')]['text'] for k,r in by.items() if k[3]=='trim')
    out+=['',f'Getrimmt gegen ungekürzt: {len(worse)} Clips schlechter {worse}, {len(better)} besser {better}, {other} von {len(by)//2} mit anderem Text.']
    clip=json.loads((OUT/'clips.json').read_text())['clips']
    rows=json.loads((OUT/'bench-time.json').read_text())
    out+=['','### Host: Zeiten, frische Prozesse','','| Länge | Threads | Clip | Läufe | Audio ms | Laden Median | Inferenz Median | Inferenz Max | Gesamt Median | Gesamt Max | RSS max MiB | Fehler |','|---|---|---|---|---|---|---|---|---|---|---|---|']
    for length in TIMED:
        for threads,cut in VARIANTS:
            p=[r for r in rows if (r['length'],r['threads'],r['cut'])==(length,threads,cut)];ok=[r for r in p if r['code']==0]
            med=lambda k:round(statistics.median(r[k] for r in ok))
            ms='/'.join(str(clip[f'{c}.{cut}']['ms']) for c in TIMED[length])
            out.append(f"| {length} | {threads} | {cut} | {len(p)} | {ms} | {med('load_ms')} | {med('infer_ms')} | {max(r['infer_ms'] for r in ok)} | {med('wall_ms')} | {max(r['wall_ms'] for r in ok)} | {max(r['rss_kb'] for r in ok)//1024} | {len(p)-len(ok)} |")
    same=all(len({r['text'] for r in rows if (r['clip'],r['cut'])==k})==1 for k in {(r['clip'],r['cut']) for r in rows})
    out+=['',f"Gleicher Text bei 2, 4 und 6 Threads: {'ja' if same else 'NEIN'}. Last (1 min) {min(r['load1'] for r in rows)} bis {max(r['load1'] for r in rows)}."]
    (OUT/'bench.md').write_text('\n'.join(out)+'\n');print('\n'.join(out))

if __name__=='__main__':
    for step in sys.argv[1:] or ('clips','text','timed','report'):globals()[step]()
