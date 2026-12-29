#!/usr/bin/env python3
"""M12.1: what Parakeet gets and understands before and after a change of the
capture code, from the very same recordings.

  python3 tests/m12_compare.py [folder with the old sources]
The folder (default build/m121-orig) holds boot/ and audio/ files that replace the
current ones for 'old'. The sentences, voices and noise of tests/m12_bench.py plus
'quiet': the same speech with a floor like the one measured on the Galaxy.
  text   every clip, 4 repetitions with inaudible dither, the same for all
         variants, two processes. Clips that old and new cut alike run once.
  time   the quiet clips of one voice, full, old and new, one process, 3 rounds
Host only, no speed of the Galaxy. Results: build/m121/compare.json and .md.
About 1000 runs, 15 to 20 minutes on a loaded host.
"""
import json,shutil,statistics,subprocess as sp,sys,tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parent))
import m11_flow
from m12_bench import ROOT,VOICES,judge,sentences,sha
from m12_trim import load,save,where
from stt_bench import MODELS
from stt_speech_m09b import room,speech_bounds,synth
OUT=ROOT/'build/m121';REPEAT=4
CONDITIONS=('clean','room','quiet')

def record(work):
    """As m12_bench.synthesis(), into its own folder."""
    def one(job):
        voice,(_,name,refs)=job
        y=synth(ROOT/f'build/stt/voice/de_DE-{voice}.onnx',refs[0],work/f'{voice}-{name}.tmp')*.5
        a,b=speech_bounds(y);y=y[a:b];rng=np.random.default_rng(int(sha(voice+name),16)%2**32)
        for condition in CONDITIONS:
            z=np.concatenate([np.zeros(38400),y,np.zeros(72000)])
            if condition=='room':z=room(z,rng)
            z=z+rng.normal(0,2 if condition=='quiet' else 100,len(z))
            (work/f'{name}-{voice}-{condition}.raw').write_bytes(np.repeat(np.clip(np.round(z),-32768,32767).astype('<i2'),2).tobytes())
    with ThreadPoolExecutor(4) as pool:list(pool.map(one,[(v,s) for v in VOICES for s in sentences()]))
def capture(work,kind,old):
    """The clips as the real capture code cuts them."""
    exe=OUT/f'clip-{kind}'
    with tempfile.TemporaryDirectory() as t:
        t=Path(t)
        for d in ('boot','audio','tests','wifi','design'):shutil.copytree(ROOT/d,t/d,ignore=shutil.ignore_patterns('__pycache__'))
        if old:
            for f in [*old.glob('boot/*'),*old.glob('audio/*')]:shutil.copy2(f,t/f.relative_to(old))
        m11_flow.compile_arm(exe,[],[str(t/'tests/m12_clip.c'),str(t/'tests/m11_render.c')])
    args=[]
    for raw in sorted(work.glob('*.raw')):args+=[raw,raw.with_suffix(f'.{kind}-full.wav'),raw.with_suffix(f'.{kind}.wav')]
    out=sp.run(['qemu-aarch64-static','-L',ROOT/'build/wpa',exe,*args],capture_output=True,text=True,check=True).stdout
    assert out.count('CLIP ')==len(args)//3*2 and 'NOCLIP' not in out,out
def probe(exe,files):return sp.run([exe,MODELS['parakeet'],'4','--text',*files],capture_output=True,text=True,check=True).stdout.splitlines()
def main(old):
    OUT.mkdir(exist_ok=True)
    host=ROOT/'build/stt/tsrc/host';exe=OUT/'probe'
    libs=[host/'b'/p for p in ('src/libtranscribe.a','ggml/src/libggml.a','ggml/src/libggml-cpu.a','ggml/src/libggml-base.a')]
    sp.run(['cc','-O2','-Wall','-Werror',f'-I{host}/src/include',ROOT/'tests/m12_probe.c','-o',exe,*libs,'-lstdc++','-lm','-lpthread'],check=True)
    jobs=[(l,n,refs,v,c) for l,n,refs in sentences() for v in VOICES for c in CONDITIONS]
    with tempfile.TemporaryDirectory(prefix='m12-compare-') as work:
        work=Path(work);record(work)
        with ThreadPoolExecutor(2) as pool:list(pool.map(lambda a:capture(work,*a),(('old',old),('new',None))))
        rng=np.random.default_rng(121);files=[];cuts={};timed=[]
        for i,(l,n,refs,v,c) in enumerate(jobs):
            clip=lambda k:load(work/f'{n}-{v}-{c}.{k}.wav')
            full=clip('old-full');assert np.array_equal(full,clip('new-full'))
            span={'full':(0,len(full))}
            for k in ('old','new'):x=clip(k);a=where(full,x) if len(x)<len(full) else 0;span[k]=(a,a+len(x))
            cuts[i]=span
            for r in range(REPEAT):
                x=full+rng.integers(-3,4,len(full)) if r else full
                for a,b in sorted(set(span.values())):
                    p=work/f'{i}.{r}.{a}-{b}.wav';save(p,x[a:b]);files.append(p)
            if c=='quiet' and v=='thorsten-high':timed.append(i)
        with ThreadPoolExecutor(2) as pool:out=[l for part in pool.map(lambda f:probe(exe,f),(files[::2],files[1::2])) for l in part]
        texts={}
        for line in out:
            if line.startswith('TEXT '):path,_,text=line[5:].partition('\t');texts[Path(path).name]=text
        assert len(texts)==len(files)
        order=[(i,k) for r in range(3) for i in timed for k in (('full','old','new')*2)[r:r+3]]
        name=lambda i,r,k:'%d.%d.%d-%d.wav'%(i,r,*cuts[i][k])
        out=probe(exe,[work/name(i,0,k) for i,k in order])
        times=[float(l.split('total=')[1].split()[0]) for l in out if l.startswith('RUN ')];assert len(times)==len(order)
    rows=[{'length':l,'sentence':n,'voice':v,'condition':c,'repeat':r,'variant':k,'clip_ms':(cuts[i][k][1]-cuts[i][k][0])//16,
           'text':texts[name(i,r,k)],**judge(refs,texts[name(i,r,k)])}
          for i,(l,n,refs,v,c) in enumerate(jobs) for r in range(REPEAT) for k in ('full','old','new')]
    timing=[{'length':jobs[i][0],'sentence':jobs[i][1],'variant':k,'ms':t} for (i,k),t in zip(order,times)]
    (OUT/'compare.json').write_text(json.dumps({'text':rows,'time':timing},indent=1,ensure_ascii=False))
    ref={(x['sentence'],x['voice'],x['condition'],x['repeat']):x['errors'] for x in rows if x['variant']=='old'}
    md=['| Aufnahme | Länge | Clip | Läufe | Cliplänge Median ms | Wortfehler | Auslassungen | Verneinung falsch | gegen vorher schlechter / besser |','|---|---|---|---|---|---|---|---|---|']
    for c in CONDITIONS:
        for l in ('short','long'):
            for k in ('full','old','new'):
                p=[x for x in rows if (x['condition'],x['length'],x['variant'])==(c,l,k)]
                d=[x['errors']-ref[x['sentence'],x['voice'],c,x['repeat']] for x in p];e,w=sum(x['errors'] for x in p),sum(x['words'] for x in p)
                md.append(f"| {c} | {l} | {k} | {len(p)} | {statistics.median(x['clip_ms'] for x in p):.0f} | {e} / {w} ({100*e/w:.1f} %) | {sum(x['omitted'] for x in p)} | "
                          f"{sum(x['negation_wrong'] for x in p)} / {sum(x['has_negation'] for x in p)} | {sum(y>0 for y in d)} / {sum(y<0 for y in d)} |")
    md+=['','| quiet, Rechenzeit Host | ungekürzt ms | vorher ms | nachher ms |','|---|---|---|---|']
    for l in ('short','long'):md.append(f'| {l} | '+' | '.join(f"{statistics.median(x['ms'] for x in timing if (x['length'],x['variant'])==(l,k)):.0f}" for k in ('full','old','new'))+' |')
    (OUT/'compare.md').write_text('\n'.join(md)+'\n');print('\n'.join(md))
    print('identical cut old/new:',{c:sum(cuts[i]['old']==cuts[i]['new'] for i,j in enumerate(jobs) if j[4]==c) for c in CONDITIONS},'of',len(jobs)//3)
if __name__=='__main__':main(Path(sys.argv[1] if sys.argv[1:] else ROOT/'build/m121-orig').resolve())
