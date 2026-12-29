#!/usr/bin/env python3
"""tinyasr as third local engine: ARM64 service under QEMU over a PTY, own test
key, fixtures instead of the real files, no device and no network.

  start    upload of C and O, order of the engines in the settings, one engine
           per recording, choice kept over a restart, Whisper and Parakeet intact
  faults   wrong hash, damaged file, missing engine, crash, only tinyasr there:
           named, never another engine by itself while chosen, never OPENAI
"""
import sys,tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
sys.argv.append('--arm')
sys.path.insert(0,str(Path(__file__).resolve().parent))
import m11_engine as m
from m11_engine import FILES,Service

def next_engine(s,name):
    s.open_speech();s.tap(45);s.close_speech()
    assert s.field('engine')==name,s.status()

def start(s):
    s.ready()
    assert s.field('tinyasr')=='MISSING'
    next_engine(s,'PARAKEET');next_engine(s,'WHISPER')              # without it as before
    assert s.install('CO')=='READY' and s.field('engine')=='WHISPER' # installing never selects
    ram=s.root/'run-stt-c'
    assert (ram/'engine').stat().st_mode&0o777==0o555 and (ram/'model').stat().st_mode&0o777==0o444
    assert (ram/'model').read_bytes()==FILES['O']
    s.text_only('Eins','LOCAL EINS')
    next_engine(s,'PARAKEET');s.until(lambda:s.field('parakeet')=='READY','copy');s.text_only('Zwei','LOCAL ZWEI')
    next_engine(s,'TINYASR')
    assert not list((s.root/'run-stt-b').iterdir())                 # the large copy is freed
    s.memory(300);s.text_only('Drei','LOCAL DREI');s.memory(3000)   # needs no large reserve
    line=s.status()
    assert ' engine=TINYASR last=TINYASR ' in line and ' threads=4 ' in line and line.endswith('tinyasr=READY') and len(line)<470,line
    s.recovery();s.start()
    s.until(lambda:s.field('tinyasr')=='READY','loaded at start')
    assert s.field('engine')=='TINYASR' and s.field('parakeet')=='INSTALLED'
    s.text_only('Vier','LOCAL VIER')
    next_engine(s,'WHISPER');s.text_only('Fuenf','LOCAL FUENF')
    s.tap(38);s.until(lambda:s.lines('panel-test')[-1]=='RUN 1','recording')
    for kind in 'CO':                                               # refused, not queued
        try:s.chunk(kind,0,FILES[kind][:m.lab.STT_CHUNK]);raise AssertionError('accepted while recording')
        except RuntimeError as err:assert str(err)=='LAB BUSY'
    s.tap(4)
    s.recovery();s.start();assert s.field('engine')=='WHISPER'
    assert s.engines()=='WBCCW' and not s.calls()
    print('Install, order of the engines, one engine per recording, kept over a restart PASS')

def faults(s):
    s.ready();C=m.lab.STT_CHUNK
    assert s.chunk('C',0,FILES['C'][:-1]+b'#')==['ERROR','HASH','0']
    assert s.chunk('O',len(FILES['O']),b'x')==['ERROR','RANGE','0']
    assert s.chunk('C',0,FILES['C'])==['STORED','C','MISSING']
    next_engine(s,'PARAKEET');next_engine(s,'WHISPER')              # half of it is not offered
    assert s.install('O')=='READY'
    next_engine(s,'PARAKEET');next_engine(s,'TINYASR')
    s.put('stt-mode','crash');s.text_only('Eins','ANSWER LOCAL TRANSCRIPTION FAILED');s.put('stt-mode')
    s.text_only('Zwei','LOCAL ZWEI')
    s.recovery()
    path=s.root/'tp-phone/stt/model-c';good=path.read_bytes()
    path.write_bytes(good[:-1]+bytes([good[-1]^1]))
    for f in (s.root/'run-stt-c').iterdir():f.unlink()
    s.start()
    s.until(lambda:any('TINYASR COULD NOT BE LOADED' in l for l in s.lines()),'cause named')
    assert s.field('tinyasr')=='DAMAGED' and s.field('engine')=='TINYASR' and s.mode()=='MODE 1 2'
    before=s.engines();s.text_only('Drei','ANSWER LOCAL MODEL NOT READY')
    assert s.engines()==before and not s.calls()
    next_engine(s,'WHISPER');s.text_only('Vier','LOCAL VIER')       # the way out
    assert s.install('O')=='READY'
    # Whisper damaged, no Parakeet: the message names the engine that works.
    s.recovery()
    for n in ('engine-b','model-b','../settings.v1'):(s.root/'tp-phone/stt'/n).unlink(missing_ok=True)
    path=s.root/'tp-phone/stt/model';good=path.read_bytes()
    path.write_bytes(good[:-1]+bytes([good[-1]^1]))
    for d in ('run-stt','run-stt-b','run-stt-c'):
        for f in (s.root/d).iterdir():f.unlink()
    s.start()
    s.until(lambda:any('CHOOSE TINYASR IN SETTINGS' in l for l in s.lines()),'way out named')
    assert s.field('engine')=='WHISPER' and s.mode()[:6]=='MODE 1'
    next_engine(s,'TINYASR');s.text_only('Fuenf','LOCAL FUENF');assert not s.calls()
    # Only tinyasr installed: used without a choice.
    s.recovery()
    for n in ('engine','model','engine-b','model-b','../settings.v1'):(s.root/'tp-phone/stt'/n).unlink(missing_ok=True)
    for d in ('run-stt','run-stt-b'):
        for f in (s.root/d).iterdir():f.unlink()
    s.start();s.until(lambda:s.field('tinyasr')=='READY','alone')
    assert s.field('engine')=='TINYASR' and s.mode()[:6]=='MODE 1'
    s.text_only('Sechs','LOCAL SECHS');assert not s.calls()
    print('Wrong hash, half install, crash, damaged file, tinyasr alone: named, nothing sent PASS')

def main():
    out=Path('build/m21/engine');out.mkdir(parents=True,exist_ok=True)
    binary=m.build(out)
    def part(f):
        with tempfile.TemporaryDirectory(prefix='tiny-') as d:
            s=Service(binary,d)
            try:f(s)
            finally:s.end()
    wanted=[f for f in (start,faults) if f.__name__ in sys.argv[1:]] or [start,faults]
    with ThreadPoolExecutor(2) as pool:
        jobs=[pool.submit(part,f) for f in wanted]
        for j in jobs:j.result()

if __name__=='__main__':main()
