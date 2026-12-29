#!/usr/bin/env python3
"""M09b: tables from the cached comparison runs (tests/stt_bench.py).

  python3 tests/stt_report.py [host|arm|timing]   -> markdown on stdout
Raw transcript and parser are scored apart, commands apart from free speech,
the M09 sentences apart from the sixteen new ones. Also lists every wrong
action (the parser chose a view other than the expected one) and, with
'arm', how often the ARM64 transcript equals the host transcript.
"""
import json,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
spec=json.loads((ROOT/'tests/stt_sentences_m09b.json').read_text())['sentences']

def load(tag):
    p=ROOT/f'build/stt-bench-{tag}.jsonl'
    return [json.loads(l) for l in p.read_text().splitlines()] if p.exists() else []

def table(rows,keys):
    out={}
    for r in rows:
        s=spec[r['sentence']]
        k=tuple(r[x] if x in r else s[x] for x in keys)
        a=out.setdefault(k,dict(cn=0,hit=0,wrong=0,exact=0,ce=0,cw=0,fn=0,fe=0,fw=0,fx=0,false=0))
        if s['kind']=='command':
            a['cn']+=1;a['hit']+=r['parser']==s['command'];a['wrong']+=r['parser'] not in ('TEXT',s['command'])
            a['exact']+=r['err']==0;a['ce']+=r['err'];a['cw']+=r['words']
        else:
            a['fn']+=1;a['fx']+=r['err']==0;a['fe']+=r['err'];a['fw']+=r['words'];a['false']+=r['parser']!='TEXT'
    return out

def show(rows,keys,title):
    print(f'\n**{title}**\n')
    print('| '+' | '.join(keys)+' | Parser-Treffer | falsche Aktion | Befehl roh exakt | Befehl WER | Diktat WER | Diktat exakt | Fehlauslösung |')
    print('|'+' --- |'*(len(keys)+7))
    for k,a in sorted(table(rows,keys).items()):
        cmd=(f'{a["hit"]}/{a["cn"]} | {a["wrong"]} | {a["exact"]}/{a["cn"]} | {a["ce"]/a["cw"]:.3f}' if a['cn'] else '– | – | – | –')
        free=(f'{a["fe"]/a["fw"]:.3f} | {a["fx"]}/{a["fn"]} | {a["false"]}' if a['fn'] else '– | – | –')
        print('| '+' | '.join(map(str,k))+f' | {cmd} | {free} |')

def main():
    tag=sys.argv[1] if sys.argv[1:] else 'host'
    rows=load(tag)
    show(rows,['engine','condition'],f'{tag}: je Engine und Bedingung, alle Sätze')
    show(rows,['engine','set'],f'{tag}: je Engine und Satzgruppe (m09 = alte sechs, new = sechzehn neue), alle Bedingungen')
    engines=sorted({r['engine'] for r in rows})
    for kind,label in (('command','Parser-Treffer je Befehl, clean, alle Stimmen'),('free','Wortfehler je Diktatsatz, clean, alle Stimmen')):
        print(f'\n**{tag}: {label}**\n')
        print('| Satz | '+' | '.join(engines)+' |\n|'+' --- |'*(len(engines)+1))
        for k,sp_ in spec.items():
            if sp_['kind']!=kind:continue
            cells=[]
            for e in engines:
                rr=[r for r in rows if r['engine']==e and r['sentence']==k and r['condition']=='clean']
                if not rr:cells.append('–');continue
                cells.append(f"{sum(r['parser']==sp_['command'] for r in rr)}/{len(rr)}" if kind=='command'
                             else f"{sum(r['err'] for r in rr)}/{sum(r['words'] for r in rr)}")
            print(f'| {k} | '+' | '.join(cells)+' |')
    print(f'\n**{tag}: falsche Aktionen**\n')
    for r in rows:
        s=spec[r['sentence']]
        if s['kind']=='command' and r['parser'] not in ('TEXT',s['command']):
            print(f'- {r["engine"]}, {r["condition"]}, {r["voice"]}, {r["sentence"]}: „{r["text"]}“ → {r["parser"]} statt {s["command"]}')
    if tag=='arm':
        host={(r['engine'],r['file']):r['text'] for r in load('host')}
        same=[r['text']==host.get((r['engine'],r['file'])) for r in rows if (r['engine'],r['file']) in host]
        print(f'\nARM64 gleich Host: {sum(same)}/{len(same)} Transkripte')
        for r in rows:
            h=host.get((r['engine'],r['file']))
            if h is not None and h!=r['text']:print(f'- {r["engine"]} {r["file"]}: ARM „{r["text"]}“, Host „{h}“')
    times={}
    for r in rows:
        if r.get('time'):
            l,i=map(int,r['time'].split())
            times.setdefault(r['engine'],[]).append((l,i))
    if times:
        print(f'\n**{tag}: Zeiten (Median, ms)**\n')
        for e,v in sorted(times.items()):
            ls=sorted(x[0] for x in v);is_=sorted(x[1] for x in v)
            print(f'- {e}: Laden {ls[len(ls)//2]}, Inferenz {is_[len(is_)//2]} (max {is_[-1]}), n={len(v)}')

if __name__=='__main__':main()
