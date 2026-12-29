#!/usr/bin/env python3
"""M09b/M09d: do the comparison workers fit the unchanged sandbox limits?

boot/lab_stt_spawn.h sets RLIMIT_AS 768 MB, RLIMIT_CPU 120 s, RLIMIT_FSIZE 0,
RLIMIT_CORE 0 and RLIMIT_NOFILE 8 (and NPROC 16 for UID 65533). The device
limit is not changed here; these are measurements only.

Three kinds of numbers, labelled and stored apart:
  native-rlimit-as  host x86 build of the same sources, natively under exactly
                    these limits (glibc: more address space per thread than
                    musl on the device, so a pass here is conservative)
  qemu-R            (--arm) the real static ARM64 musl binary under qemu-user,
                    guest address space reserved with qemu -R. qemu-user
                    ignores RLIMIT_AS; -R is the closest emulation of it for
                    the device binary, not the device itself
  physical          resident memory of the worker (VmHWM, RssAnon, RssFile)
                    without an address space limit; native host run only.
                    Under qemu the host RSS is the emulator's and is recorded
                    as qemu_host_rss, never as a device value

Subtests, each stored separately per mode, clip and engine in
build/stt-m09d/limits-<mode>-<clip>-<engine>.json:
  upper     one run at the upper bound (--upper, default 4096 MiB). It must
            be a real complete transcription: exit 0, AI TEXT present, no
            "STT INCOMPLETE" and at least 60 % of the reference word count.
            Its transcript is the expected result of every other run.
  fixed     the limits of --limits (MiB, default 768), each: exit code and
            whether the transcript equals the upper bound transcript
  model64   limit = model size + 64 MiB: a memory-mapped model counts in
            full against the address space
  bisect    (--bisect) the smallest limit (16 MiB steps) that still gives
            the upper bound transcript in every one of --repeat runs (default
            3 on the host, where glibc arenas make the need thread-dependent:
            the same limit can pass or abort; 1 under qemu). Only when the upper bound run is
            complete; otherwise no minimum is reported and the exit code is 1.
Clip: --clip <wav> (references from build/stt-m09d/<name>.json, written by
tests/stt_m09d_clip.py) or by default the longest M09b clip.
The M09b results build/stt-limits-{host,arm}.json are not touched.
"""
import argparse,json,os,resource,signal,subprocess as sp,sys,threading,time
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent))
from stt_bench import MODELS,engine_cmd,score,words,sha256

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'build/stt-m09d'
MIB=2**20

def limited(as_bytes):
    def apply():
        for res,val in ((resource.RLIMIT_AS,as_bytes),(resource.RLIMIT_CPU,120),(resource.RLIMIT_FSIZE,0),
                        (resource.RLIMIT_CORE,0),(resource.RLIMIT_NOFILE,8)):
            if val is not None:resource.setrlimit(res,(val,val))
    return apply

def run(cmd,wav,as_bytes,arm,timeout):
    """as_bytes None: no address space limit (physical memory run)."""
    if arm:   # the limits apply to qemu itself only where harmless; AS is emulated with -R
        argv=['qemu-aarch64-static',*(['-R',str(as_bytes)] if as_bytes else []),*cmd,'4']
        pre=None
    else:
        argv=[*cmd,'4'];pre=limited(as_bytes)
    keys=('VmPeak','VmHWM','RssAnon','RssFile')
    peak=dict.fromkeys(keys,0)
    t=time.monotonic();error=''
    # stderr through a pipe, never a regular file: RLIMIT_FSIZE 0 would kill the
    # worker with SIGXFSZ on its first stderr write (the sandbox gives /dev/null).
    p=sp.Popen(argv,stdin=sp.PIPE,stdout=sp.PIPE,stderr=sp.PIPE,env={},preexec_fn=pre,close_fds=True,start_new_session=True)
    errbuf=[]
    reader=threading.Thread(target=lambda:errbuf.append(p.stderr.read()),daemon=True);reader.start()
    try:p.stdin.write(wav)
    except BrokenPipeError:pass             # worker refused before reading all
    try:p.stdin.close()
    except BrokenPipeError:pass
    while p.poll() is None:
        if time.monotonic()-t>timeout:
            try:os.killpg(p.pid,signal.SIGKILL)
            except ProcessLookupError:pass
            p.wait();error=f'timeout after {timeout} s';break
        try:
            for line in Path(f'/proc/{p.pid}/status').read_text().splitlines():
                k,_,v=line.partition(':')
                if k in peak:peak[k]=max(peak[k],int(v.split()[0]))
        except (OSError,ValueError):pass
        time.sleep(.005)
    out=p.stdout.read().decode('utf-8','replace')
    reader.join(5)
    stderr=(errbuf[0] if errbuf else b'').decode('utf-8','replace')
    incomplete=next((l[15:] for l in stderr.splitlines() if l.startswith('STT INCOMPLETE ')),'')
    text=next((l[8:] for l in out.splitlines() if l.startswith('AI TEXT ')),'')
    if p.returncode is not None and p.returncode<0 and not error:error=f'signal {-p.returncode}'
    return {'rc':None if error.startswith('timeout') else p.returncode,'text':text,'incomplete':incomplete,'error':error,'stderr_bytes':len(stderr),
            'seconds':round(time.monotonic()-t,1),**{k.lower()+'_mb':peak[k]//1024 for k in keys}}

def clip_refs(path):
    """Reference variants, one list per sentence in the clip."""
    meta=OUT/(path.stem+'.json')
    if meta.exists():return json.loads(meta.read_text())['ref']
    spec=json.loads((ROOT/'tests/stt_sentences_m09b.json').read_text())['sentences']
    clips=json.loads((ROOT/'build/stt/speech-m09b/clips.json').read_text())['clips']
    c=next(c for c in clips if c['file']==path.name)
    return [spec[c['sentence']]['ref']]

def ref_score(refs,text):
    """Lowest word error over the combinations of per-sentence variants."""
    combos=[[]]
    for variants in refs:combos=[c+[v] for c in combos for v in variants][:256]
    return score([' '.join(c) for c in combos],text)

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('engines',nargs='?',help='comma separated (default: base,small,parakeet[,parakeet-q8 on host])')
    ap.add_argument('--arm',action='store_true',help='ARM64 binaries under qemu-user with -R')
    ap.add_argument('--bisect',action='store_true')
    ap.add_argument('--clip',type=Path,help='WAV (default: longest M09b clip)')
    ap.add_argument('--limits',default='768',help='MiB, comma separated, e.g. 768,1536')
    ap.add_argument('--upper',type=int,default=4096,help='upper bound in MiB')
    ap.add_argument('--timeout',type=float,help='seconds per run (default 300 host, 1800 arm)')
    ap.add_argument('--repeat',type=int,help='runs per fixed limit and bisection probe (default 3 host, 1 arm)')
    args=ap.parse_args()
    arm=args.arm
    mode='qemu-R' if arm else 'native-rlimit-as'
    timeout=args.timeout or (1800 if arm else 300)
    repeat=args.repeat or (1 if arm else 3)
    engines=args.engines.split(',') if args.engines else ['base','small','parakeet']+([] if arm else ['parakeet-q8'])
    if args.clip:clip=args.clip.resolve()
    else:
        clips=json.loads((ROOT/'build/stt/speech-m09b/clips.json').read_text())['clips']
        clip=ROOT/'build/stt/speech-m09b'/max(clips,key=lambda c:c['seconds'])['file']
    wav=clip.read_bytes();refs=clip_refs(clip)
    seconds=(len(wav)-44)/32000
    ref_words=len(words(' '.join(v[0] for v in refs)))
    print(f'{mode}: clip {clip.name} {seconds:.2f} s, sha256 {sha256(clip)[:16]}…, {ref_words} reference words')
    OUT.mkdir(parents=True,exist_ok=True)
    limits=[int(x) for x in args.limits.split(',')]
    fails=0
    for e in engines:
        cmd=engine_cmd('arm' if arm else 'host',e)
        size=MODELS[e].stat().st_size
        res={'mode':mode,'engine':e,'clip':clip.name,'clip_sha256':sha256(clip),'clip_seconds':seconds,
             'worker':str(Path(cmd[0]).relative_to(ROOT)),'worker_sha256':sha256(cmd[0]),'model_sha256':sha256(cmd[1]),
             'model_mib':size//MIB,'measured':time.strftime('%Y-%m-%dT%H:%M:%S%z')}
        up=run(cmd,wav,args.upper*MIB,arm,timeout)
        err,n=ref_score(refs,up['text'])
        hyp=len(words(up['text']))
        up['complete']=up['rc']==0 and bool(up['text']) and not up['incomplete'] and hyp>=0.6*ref_words
        up.update(limit_mib=args.upper,word_errors=err,ref_words=n,hyp_words=hyp)
        res['upper']=up
        print(f'{e:11} upper {args.upper} MiB: rc={up["rc"]} {"complete" if up["complete"] else "NOT COMPLETE"} '
              f'err {err}/{n}, {up["seconds"]} s  {up["text"][:100]}{"  INCOMPLETE "+up["incomplete"] if up["incomplete"] else ""}'
              f'{"  "+up["error"] if up["error"] else ""}')
        def same(r):return r['rc']==0 and r['text']==up['text'] and not r['incomplete']
        def probe(lim):
            rs=[run(cmd,wav,lim*MIB,arm,timeout) for _ in range(repeat)]
            return rs,sum(same(r) for r in rs)
        res['fixed']={}
        for lim in limits:
            rs,ok=probe(lim)
            res['fixed'][str(lim)]={'runs':rs,'complete_runs':ok,'repeat':repeat,
                                    'same_as_upper':(ok==repeat) if up['complete'] else None}
            verdict=(f'PASS {ok}/{repeat}' if ok==repeat else f'no complete result {ok}/{repeat}') if up['complete'] else 'not comparable'
            bad=next((r for r in rs if not same(r)),None)
            print(f'{e:11} {lim:5} MiB: rc={",".join(str(r["rc"]) for r in rs)} {verdict}, {rs[0]["seconds"]} s'
                  f'{"  "+bad["text"][:60] if bad and bad["text"] else ""}{"  "+bad["error"] if bad and bad["error"] else ""}')
        tight=(size+64*MIB)//MIB
        r=run(cmd,wav,tight*MIB,arm,timeout)
        r['limit_mib']=tight;r['same_as_upper']=same(r) if up['complete'] else None
        res['model64']=r
        print(f'{e:11} model+64 = {tight} MiB: rc={r["rc"]}')
        if arm:
            res['qemu_host_rss']={'vmhwm_mb':up['vmhwm_mb'],'note':'host RSS of the qemu process at the upper bound, '
                                  'emulator included, not a device value'}
        else:
            ph=run(cmd,wav,None,False,timeout)
            res['physical']={k:ph[k] for k in ('rc','vmhwm_mb','rssanon_mb','rssfile_mb','vmpeak_mb')}
            print(f'{e:11} physical (no AS limit, host): VmHWM {ph["vmhwm_mb"]} MB, RssAnon {ph["rssanon_mb"]} MB, '
                  f'RssFile {ph["rssfile_mb"]} MB, VmPeak {ph["vmpeak_mb"]} MB')
        if args.bisect:
            if not up['complete']:
                res['bisect']={'min_mib':None,'reason':'upper bound gave no complete transcription'}
                print(f'{e:11} smallest working limit: none reported (upper bound not complete)')
                fails+=1
            else:
                lo,hi=256,args.upper
                while hi-lo>16:
                    mid=(lo+hi)//2
                    if probe(mid)[1]==repeat:hi=mid
                    else:lo=mid
                res['bisect']={'min_mib':hi,'step_mib':16,'repeat':repeat,
                               'criterion':'same complete transcript as the upper bound in every run'}
                print(f'{e:11} smallest working {mode} limit: {hi} MiB')
        (OUT/f'limits-{mode}-{clip.stem}-{e}.json').write_text(json.dumps(res,ensure_ascii=False,indent=1))
    print('results in',OUT.relative_to(ROOT)/f'limits-{mode}-{clip.stem}-*.json')
    # Not fitting a limit is a finding, not a failure; an incomplete upper bound is.
    sys.exit(1 if fails else 0)

if __name__=='__main__':main()
