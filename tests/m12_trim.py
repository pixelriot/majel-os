#!/usr/bin/env python3
"""M12: does leaving out silence change what Parakeet understands?

Same capture as tests/m12_bench.py. Every clip runs several times with a
different inaudible dither (+-3 of 32768), because the model already reacts to
that. The variants of one repetition share the same dither:
  full      as recorded
  shift     control: 30 ms of silence less at the start, nothing else
  trim      what boot/lab_voice.h sends (600 ms kept on both sides)
  keep400   400 ms kept on both sides (start only where trim cut something)
Host only, model loaded once per process, two processes. Accuracy, no times.
  python3 tests/m12_trim.py [repetitions [seed [variant ...]]]
Result build/m12/trim.md. About 0.7 s per run on a loaded host.
The first series of M12 (build/m12/trim-kandidaten.md) was made while the
renderer still kept 400 ms: there 'trim' is 400 ms and 'keep600' this one.
"""
import json,subprocess as sp,sys,tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parent))
from m12_bench import CLIPS,CONDITIONS,OUT,ROOT,VOICES,judge,sentences
from stt_bench import MODELS

VARIANTS=('full','shift','trim','keep400')
def load(p):return np.frombuffer(p.read_bytes()[44:],'<i2').astype(np.int32)
def save(p,x):
    x=np.clip(x,-32768,32767).astype('<i2').tobytes();n=len(x)
    p.write_bytes(b'RIFF'+(36+n).to_bytes(4,'little')+b'WAVEfmt '+bytes([16,0,0,0,1,0,1,0,0x80,0x3e,0,0,0,0x7d,0,0,2,0,16,0])+b'data'+n.to_bytes(4,'little')+x)
def where(full,trim):
    """Start of the trimmed clip inside the whole one: the same samples."""
    probe=trim[2000:6000];step=320
    best=min(range(0,len(full)-len(trim)+1,step),key=lambda o:np.abs(full[o+2000:o+6000]-probe).sum())
    return best
def main(repeat,seed,variants):
    probe=OUT/'probe';host=ROOT/'build/stt/tsrc/host'
    libs=[host/'b'/p for p in ('src/libtranscribe.a','ggml/src/libggml.a','ggml/src/libggml-cpu.a','ggml/src/libggml-base.a')]
    sp.run(['cc','-O2','-Wall','-Werror',f'-I{host}/src/include',ROOT/'tests/m12_probe.c','-o',probe,*libs,'-lstdc++','-lm','-lpthread'],check=True)
    jobs=[(l,n,refs,v,c) for l,n,refs in sentences() for v in VOICES for c in CONDITIONS]
    with tempfile.TemporaryDirectory(prefix='m12-trim-') as work:
        work=Path(work);files=[]
        rng=np.random.default_rng(seed)
        for i,(l,n,refs,v,c) in enumerate(jobs):
            full,trim=load(CLIPS/f'{n}-{v}-{c}.full.wav'),load(CLIPS/f'{n}-{v}-{c}.trim.wav')
            a=where(full,trim);b=a+len(trim)
            for r in range(repeat):
                x=full+rng.integers(-3,4,len(full)) if r or seed!=5 else full
                cut={'full':x,'shift':x[480:],'trim':x[a:b],'keep400':x[a+3200 if a else 0:b-3200]}
                for k in variants:
                    p=work/f'{i}.{r}.{k}.wav';save(p,cut[k]);files.append(p)
        def run(part):return sp.run([probe,MODELS['parakeet'],'4','--text',*part],capture_output=True,text=True,check=True).stdout
        with ThreadPoolExecutor(2) as pool:out=''.join(pool.map(run,(files[::2],files[1::2])))
    rows=[]
    for line in out.splitlines():
        if not line.startswith('TEXT '):continue
        path,_,text=line[5:].partition('\t');i,r,k,_=Path(path).name.split('.')
        l,n,refs,v,c=jobs[int(i)]
        rows.append({'length':l,'sentence':n,'voice':v,'condition':c,'repeat':int(r),'variant':k,'text':text,**judge(refs,text)})
    assert len(rows)==len(files)
    (OUT/'trim.json').write_text(json.dumps(rows,indent=1,ensure_ascii=False))
    lines=[f'### Host: Stille weglassen, {repeat} Wiederholungen je Clip','','| Länge | Clip | Läufe | Wortfehler | Auslassungen | Verneinung falsch | gegen ungekürzt schlechter / besser |','|---|---|---|---|---|---|---|']
    ref={(x['sentence'],x['voice'],x['condition'],x['repeat']):x['errors'] for x in rows if x['variant']=='full'}
    for l in ('short','long'):
        for k in variants:
            p=[x for x in rows if x['length']==l and x['variant']==k];d=[x['errors']-ref[x['sentence'],x['voice'],x['condition'],x['repeat']] for x in p]
            neg=[x for x in p if x['has_negation']]
            lines.append(f"| {l} | {k} | {len(p)} | {sum(x['errors'] for x in p)} / {sum(x['words'] for x in p)} ({100*sum(x['errors'] for x in p)/sum(x['words'] for x in p):.1f} %) | {sum(x['omitted'] for x in p)} | "
                         f"{sum(x['negation_wrong'] for x in p)} / {len(neg)} | {sum(e>0 for e in d)} / {sum(e<0 for e in d)} |")
    (OUT/'trim.md').write_text('\n'.join(lines)+'\n');print('\n'.join(lines))
if __name__=='__main__':main(int(sys.argv[1]) if sys.argv[1:] else 5,int(sys.argv[2]) if sys.argv[2:] else 5,tuple(sys.argv[3:]) or VARIANTS)
