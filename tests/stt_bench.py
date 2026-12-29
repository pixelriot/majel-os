#!/usr/bin/env python3
"""M09b: Whisper Base Q5_1, Whisper Small Q5_1 and Parakeet TDT 0.6B v3 on the
same synthetic clips (tests/stt_speech_m09b.py). No device, no network.

Every engine runs as the service would start it: one WAV on stdin, model and
thread count as arguments, empty environment, the AI HEARD / AI TEXT contract.
Scored separately:
  raw     word errors of AI TEXT against the fixed references (lowest over
          the variants in tests/stt_sentences_m09b.json)
  parser  result of the unchanged MAJEL parser (boot/lab_command.h) on AI TEXT
Commands and free speech are reported apart, per condition (clean, room, cut).

  --arch host   x86 builds of the same sources (fast, all clips)
  --arch arm    the real ARM64 binaries under qemu-user (slow: use --voices,
                --conditions); times are emulation times
M09d cache: results go to build/stt-m09d/bench-<tag>.jsonl (tag = arch unless
--tag). A cached result is reused only when its key matches: engine, SHA-256
of worker, model and clip, architecture (and the qemu version for arm),
thread count and the scoring version (SCORE_VERSION plus the hashes of the
sentence file, tests/stt_command.c and boot/lab_command.h). A changed binary,
model, clip or scoring never takes over an old result; stale rows stay in the
file and are ignored. Rows that ended in a timeout or a start failure are not
reused. The M09b results (build/stt-bench-{host,arm,timing}.jsonl, no key)
are a read-only reference: never appended, never used as cache;
--reference compares the new rows with them (same engine and clip) and
--fail-on-regression fails if a clip that was correct in M09b no longer is.
Each worker run has a time limit (--timeout, default 120 s host, 1200 s arm);
on expiry its process group is killed and the row records the timeout.
Memory (host only, polled every 10 ms from /proc): VmHWM, RssAnon and RssFile
peak of the worker. On the device a memory-mapped model is served from the
RAM copy in /run/stt, so RssFile is not extra memory; RssAnon is.
"""
import argparse,functools,hashlib,json,os,re,signal,subprocess as sp,sys,tempfile,time
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
S=ROOT/'build/stt'
OUT=ROOT/'build/stt-m09d'
SCORE_VERSION=2          # 1: M09b. Raise when words(), score() or the row fields change.
REFERENCE={'host':ROOT/'build/stt-bench-host.jsonl','arm':ROOT/'build/stt-bench-arm.jsonl'}
MODELS={
    'base':S/'ggml-base-q5_1.bin',
    'small':S/'candidates/ggml-small-q5_1.bin',
    'parakeet':S/'parakeet/parakeet-tdt-0.6b-v3-Q4_K_M.gguf',
    'parakeet-q8':S/'parakeet/parakeet-tdt-0.6b-v3-Q8_0.gguf',
}
BINARIES={
    'host':{'whisper':S/'x86/majel-stt-x86','parakeet':S/'parakeet/majel-parakeet-x86'},
    'arm':{'whisper':S/'majel-stt','parakeet':S/'parakeet/majel-parakeet'},
}
def engine_cmd(arch,engine):
    kind='parakeet' if engine.startswith('parakeet') else 'whisper'
    return [str(BINARIES[arch][kind]),str(MODELS[engine])]

def words(text):
    t=text.upper().replace('ß','SS').replace('ẞ','SS')
    t=re.sub(r'(?<![0-9A-ZÄÖÜ])-(?=[0-9])','MINUS ',t)     # "-3" is "MINUS 3"
    return re.findall(r'[A-ZÄÖÜ0-9]+',t)
def distance(a,b):
    row=list(range(len(b)+1))
    for i,x in enumerate(a,1):
        prev,row=row,[i]
        for j,y in enumerate(b,1):row.append(min(row[-1]+1,prev[j]+1,prev[j-1]+(x!=y)))
    return row[-1]
def score(refs,text):
    hyp=words(text)
    return min(((distance(words(r),hyp),len(words(r))) for r in refs),key=lambda e:e[0]/e[1])

@functools.lru_cache(maxsize=None)
def sha256(path):
    h=hashlib.sha256()
    with open(path,'rb') as f:
        for block in iter(lambda:f.read(1<<20),b''):h.update(block)
    return h.hexdigest()

@functools.lru_cache(maxsize=None)
def emulator():
    try:return sp.run(['qemu-aarch64-static','--version'],capture_output=True,text=True).stdout.splitlines()[0]
    except (OSError,IndexError):return 'unknown'

def scoring_id(sentences):
    parts=[str(SCORE_VERSION)]+[sha256(p) for p in (sentences,ROOT/'tests/stt_command.c',ROOT/'boot/lab_command.h')]
    return hashlib.sha256(' '.join(parts).encode()).hexdigest()[:16]

def cache_key(engine,cmd,clip,arch,threads,scoring):
    k={'engine':engine,'worker_sha256':sha256(cmd[0]),'model_sha256':sha256(cmd[1]),'clip_sha256':sha256(clip),
       'arch':arch,'threads':threads,'scoring':scoring}
    if arch=='arm':k['emulator']=emulator()
    return k

def run(cmd,wav,threads,measure,timeout=None):
    """One worker run as the service starts it. Returns rc (None on timeout),
    the AI/STT lines, wall seconds, memory peaks (host) and an error text."""
    peak={'VmHWM':0,'RssAnon':0,'RssFile':0,'VmPeak':0}
    t=time.monotonic()
    error=''
    with tempfile.TemporaryFile() as errf:
        try:
            p=sp.Popen([*cmd,str(threads)],stdin=sp.PIPE,stdout=sp.PIPE,stderr=errf,env={},start_new_session=True)
        except OSError as e:
            return None,{},0.0,None,f'start failed: {e}'
        try:p.stdin.write(wav)
        except BrokenPipeError:pass             # worker refused before reading all
        try:p.stdin.close()
        except BrokenPipeError:pass
        status=Path(f'/proc/{p.pid}/status')
        while p.poll() is None:
            if timeout and time.monotonic()-t>timeout:
                try:os.killpg(p.pid,signal.SIGKILL)
                except ProcessLookupError:pass
                p.wait()
                error=f'timeout after {timeout} s, process group killed'
                break
            if measure:
                try:
                    for line in status.read_text().splitlines():
                        k,_,v=line.partition(':')
                        if k in peak:peak[k]=max(peak[k],int(v.split()[0]))
                except (OSError,ValueError):pass
            time.sleep(.01)
        out=p.stdout.read().decode('utf-8','replace')
        errf.seek(0)
        incomplete=next((l for l in errf.read(65536).decode('utf-8','replace').splitlines() if l.startswith('STT INCOMPLETE ')),'')
    lines={l.split(' ',2)[1] if l.startswith('AI ') else 'TIME':l.split(' ',2)[2] if l.startswith('AI ') else l[9:]
           for l in out.splitlines() if l.startswith(('AI HEARD ','AI TEXT ','STT TIME '))}
    if incomplete:lines['INCOMPLETE']=incomplete[15:]
    return (None if error else p.returncode),lines,time.monotonic()-t,peak if measure else None,error

def summary(rows,spec):
    out={}
    for r in rows:
        s=spec[r['sentence']]
        k=(r['engine'],r['condition'])
        a=out.setdefault(k,{'cmd_n':0,'cmd_hit':0,'cmd_raw_exact':0,'cmd_err':0,'cmd_words':0,'cmd_wrong_view':0,
                             'free_n':0,'free_exact':0,'free_err':0,'free_words':0,'free_false':0,
                             'infer':[],'load':[],'fail':0,'incomplete':0,'timeout':0})
        if r['rc'] not in (0,25):a['fail']+=1
        a['incomplete']+=bool(r.get('incomplete'))
        a['timeout']+=r.get('error','').startswith('timeout')
        if r.get('time'):
            l,i=map(int,r['time'].split());a['load'].append(l);a['infer'].append(i)
        if s['kind']=='command':
            a['cmd_n']+=1;a['cmd_hit']+=r['parser']==s['command'];a['cmd_raw_exact']+=r['err']==0
            a['cmd_err']+=r['err'];a['cmd_words']+=r['words']
            a['cmd_wrong_view']+=r['parser'] not in ('TEXT',s['command'])
        else:
            a['free_n']+=1;a['free_exact']+=r['err']==0;a['free_err']+=r['err'];a['free_words']+=r['words']
            a['free_false']+=r['parser']!='TEXT'
    return out

def median(v):
    v=sorted(v);return v[len(v)//2] if v else 0

def correct(r,s):
    return r['parser']==s['command'] if s['kind']=='command' else r['err']==0

def compare_reference(rows,spec,arch):
    """M09b rows (read only) against the new rows for the same engine and clip."""
    ref={}
    p=REFERENCE[arch]
    if p.exists():
        for line in p.read_text().splitlines():
            r=json.loads(line);ref[(r['engine'],r['file'])]=r
    pairs=[(ref[(r['engine'],r['file'])],r) for r in rows if (r['engine'],r['file']) in ref]
    same=sum(a['text']==b['text'] for a,b in pairs)
    regress=[(a,b) for a,b in pairs if correct(a,spec[a['sentence']]) and not correct(b,spec[b['sentence']])]
    gained=[(a,b) for a,b in pairs if not correct(a,spec[a['sentence']]) and correct(b,spec[b['sentence']])]
    print(f'\nM09b reference {p.relative_to(ROOT)}: {len(pairs)} clips compared, {same} identical texts, '
          f'{len(regress)} regressions on previously correct clips, {len(gained)} newly correct')
    for a,b in pairs:
        if a['text']!=b['text']:
            print(f'  changed {b["engine"]} {b["file"]}: M09b „{a["text"]}“ -> now „{b["text"]}“'
                  f'{" (incomplete: "+b["incomplete"]+")" if b.get("incomplete") else ""}')
    for a,b in regress:print(f'  REGRESSION {b["engine"]} {b["file"]}')
    return {'compared':len(pairs),'identical':same,'regressions':[b['file'] for a,b in regress],
            'newly_correct':[b['file'] for a,b in gained]}

def main(argv=None):
    ap=argparse.ArgumentParser()
    ap.add_argument('--arch',choices=['host','arm'],default='host')
    ap.add_argument('--engines',default='base,small,parakeet')
    ap.add_argument('--voices',default='thorsten-medium,thorsten-high,kerstin-low')
    ap.add_argument('--conditions',default='clean,room,cut')
    ap.add_argument('--sets',default='m09,new')
    ap.add_argument('--sentences',help='only these sentence ids (comma separated)')
    ap.add_argument('--threads',type=int,default=4)
    ap.add_argument('--tag',help='cache name instead of the arch, e.g. timing')
    ap.add_argument('--timeout',type=float,help='seconds per worker run (default 120 host, 1200 arm)')
    ap.add_argument('--binary',action='append',default=[],metavar='KIND=PATH',
                    help='other worker for whisper or parakeet, e.g. the M09b reference build')
    ap.add_argument('--clips',type=Path,default=S/'speech-m09b',help='clip directory with clips.json')
    ap.add_argument('--out',type=Path,default=OUT)
    ap.add_argument('--reference',action='store_true',help='compare with the M09b results')
    ap.add_argument('--fail-on-regression',action='store_true')
    args=ap.parse_args(argv)
    timeout=args.timeout or (1200 if args.arch=='arm' else 120)
    binaries=dict(BINARIES[args.arch])
    for b in args.binary:
        kind,_,path=b.partition('=');binaries[kind]=Path(path).resolve()
    def cmd_for(e):
        return [str(binaries['parakeet' if e.startswith('parakeet') else 'whisper']),str(MODELS[e])]
    sentences=ROOT/'tests/stt_sentences_m09b.json'
    spec=json.loads(sentences.read_text())['sentences']
    speech=args.clips
    clips=json.loads((speech/'clips.json').read_text())
    assert clips['sentences_sha256']==sha256(sentences),\
        'clips do not match the sentence file: rerun tests/stt_speech_m09b.py'
    sp.run(['cc','-Wall','-Werror',str(ROOT/'tests/stt_command.c'),'-o',str(ROOT/'build/stt-command')],check=True)
    engines=args.engines.split(',')
    for e in engines:
        for f in cmd_for(e):
            if not Path(f).exists():sys.exit(f'FEHLT: {f}')
    scoring=scoring_id(sentences)
    for e in engines:
        c=cmd_for(e)
        print(f'{e:11} worker {sha256(c[0])[:16]}… model {sha256(c[1])[:16]}… ({Path(c[0]).name}, {Path(c[1]).name})')
    tag=args.tag or args.arch
    args.out.mkdir(parents=True,exist_ok=True)
    cache=args.out/f'bench-{tag}.jsonl'
    done={};stale=0
    if cache.exists():
        for line in cache.read_text().splitlines():
            r=json.loads(line)
            if r.get('error'):continue          # timeouts and start failures are measured again
            done[json.dumps(r.get('key'),sort_keys=True)]=r
    todo=[c for c in clips['clips'] if c['voice'] in args.voices.split(',') and c['condition'] in args.conditions.split(',')
          and spec[c['sentence']]['set'] in args.sets.split(',')
          and (not args.sentences or c['sentence'] in args.sentences.split(','))]
    rows=[];hits=0;fresh=0
    with cache.open('a') as log:
        for e in engines:
            cmd=cmd_for(e)
            for c in todo:
                key=cache_key(e,cmd,speech/c['file'],args.arch,args.threads,scoring)
                k=json.dumps(key,sort_keys=True)
                if k in done:
                    hits+=1;rows.append(done[k]);continue
                s=spec[c['sentence']]
                rc,lines,secs,peak,error=run(cmd,(speech/c['file']).read_bytes(),args.threads,args.arch=='host',timeout)
                text=lines.get('TEXT','') if rc==0 else ''
                err,n=score(s['ref'],text)
                view=sp.check_output([str(ROOT/'build/stt-command'),text.encode(),str(s['current'])]).decode().strip()
                r={'engine':e,'file':c['file'],'sentence':c['sentence'],'voice':c['voice'],'condition':c['condition'],
                   'rc':rc,'heard':lines.get('HEARD',''),'text':text,'err':err,'words':n,'parser':view,
                   'time':lines.get('TIME',''),'wall_s':round(secs,2),'mem_kb':peak,'key':key,
                   'measured':time.strftime('%Y-%m-%dT%H:%M:%S%z')}
                if lines.get('INCOMPLETE'):r['incomplete']=lines['INCOMPLETE']
                if error:r['error']=error
                log.write(json.dumps(r,ensure_ascii=False)+'\n');log.flush()
                if not error:done[k]=r
                fresh+=1;rows.append(r)
                ok='OK ' if correct(r,s) else '-- '
                note=f'  ERROR {error}' if error else f'  INCOMPLETE {r["incomplete"]}' if r.get('incomplete') else ''
                print(f'{e:11} {c["condition"]:5} {c["voice"]:15} {c["sentence"]:12} rc={rc} {ok}{view:10} '
                      f'err={err}/{n} {secs:5.1f}s  {text}{note}',flush=True)
    if cache.exists():
        stale=sum(1 for line in cache.read_text().splitlines()
                  if json.dumps(json.loads(line).get('key'),sort_keys=True) not in
                  {json.dumps(r['key'],sort_keys=True) for r in rows})
    print(f'\ncache {cache.relative_to(ROOT)}: {fresh} new measurements, {hits} cached with matching key, '
          f'{stale} other rows not used (other key, other selection or error)')
    table=summary(rows,spec)
    print(f'{args.arch}: {len(todo)} clips per engine'+(' (QEMU emulation times)' if args.arch=='arm' else ''))
    print(f'{"engine":11} {"cond":5} | {"parser hits":>11} {"wrong view":>10} {"raw exact":>9} {"cmd WER":>7} |'
          f' {"free WER":>8} {"exact":>7} {"false cmd":>9} | {"load ms":>7} {"infer ms":>8} {"fail":>4} {"incompl":>7} {"timeout":>7}')
    for (e,cond),a in sorted(table.items()):
        print(f'{e:11} {cond:5} | {a["cmd_hit"]:>5}/{a["cmd_n"]:<5} {a["cmd_wrong_view"]:>10} {a["cmd_raw_exact"]:>4}/{a["cmd_n"]:<4}'
              f' {a["cmd_err"]/max(1,a["cmd_words"]):7.3f} | {a["free_err"]/max(1,a["free_words"]):8.3f}'
              f' {a["free_exact"]:>3}/{a["free_n"]:<3} {a["free_false"]:>9} | {median(a["load"]):>7} {median(a["infer"]):>8}'
              f' {a["fail"]:>4} {a["incomplete"]:>7} {a["timeout"]:>7}')
    if args.arch=='host':
        for e in engines:
            m=[r['mem_kb'] for r in rows if r['engine']==e and r['mem_kb']]
            if m:print(f'{e:11} peak VmHWM {max(x["VmHWM"] for x in m)//1024} MB, RssAnon {max(x["RssAnon"] for x in m)//1024} MB,'
                       f' RssFile {max(x["RssFile"] for x in m)//1024} MB, VmPeak {max(x["VmPeak"] for x in m)//1024} MB')
    result={'rows':rows,'summary':{f'{e}/{c}':a for (e,c),a in table.items()},'new':fresh,'cached':hits}
    if args.reference:result['reference']=compare_reference(rows,spec,args.arch)
    (args.out/f'bench-{tag}.json').write_text(json.dumps(result,ensure_ascii=False,indent=1))
    if args.fail_on_regression and result.get('reference',{}).get('regressions'):
        sys.exit('regression on clips that were correct in M09b')
    return result

if __name__=='__main__':main()
