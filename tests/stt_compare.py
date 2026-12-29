"""Offline desktop comparison on synthetic M09 WAVs. Run after tests/stt_speech.py."""
import argparse, json, os, re, subprocess as sp
from pathlib import Path

def words(s):
    return re.findall(r'\w+',s.upper().replace('ẞ','SS').replace('TOKYO','TOKIO'))

def distance(a,b):
    row=list(range(len(b)+1))
    for i,x in enumerate(a,1):
        prev,row=row,[i]
        for j,y in enumerate(b,1):
            row.append(min(row[-1]+1,prev[j]+1,prev[j-1]+(x!=y)))
    return row[-1]

def transcribe(name,path):
    if name=='parakeet':
        res=sp.check_output(['hex','transcribe','--model','parakeet_v3','--language','de','--json',path],timeout=60)
        return json.loads(res)['text']
    model='candidates/ggml-small-q5_1.bin' if name=='small' else 'ggml-base-q5_1.bin'
    env={k:v for k,v in os.environ.items() if not k.startswith('MAJEL_STT_')}
    if name=='unprompted':env['MAJEL_STT_PROMPT']='-'
    result=sp.run(['build/stt/x86/majel-stt-x86','build/stt/'+model,'4'],input=path.read_bytes(),stdout=sp.PIPE,env=env,timeout=60)
    if result.returncode==25:return ''
    result.check_returncode()
    return next(x[9:] for x in result.stdout.decode().splitlines() if x.startswith('AI HEARD '))

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('model',choices=['base','unprompted','small','parakeet'])
    args=p.parse_args()
    root=Path('build/stt/speech')
    data=json.loads((root/'sentences.json').read_text())
    sp.run(['cc','-O2','tests/stt_command.c','-o','build/compare-command-'+args.model],check=True)
    total=errors=hits=cmds=false=exact=free=free_exact=0
    for name,(_,expected,command) in data['sentences'].items():
        for voice in data['voices']:
            path=root/f'{name}-{voice}.wav'
            text=transcribe(args.model,path)
            ref,hyp=words(expected),words(text)
            errors+=distance(ref,hyp);total+=len(ref);exact+=ref==hyp
            view=sp.check_output(['build/compare-command-'+args.model,text.upper().encode('latin1','replace')]).decode().strip()
            if command:cmds+=1;hits+=view==command
            else:
                free+=1
                free_exact+=ref==hyp
                false+=view!='TEXT'
            print(name,voice,view,text,flush=True)
    print(args.model,'word errors',errors,total,'exact',exact,'commands',hits,cmds,
          'free speech',free_exact,free,'false commands',false)
