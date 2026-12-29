#!/usr/bin/env python3
"""One explicit local five-second recording in hero2lte recovery."""
from array import array
from datetime import datetime
import math
import os
from pathlib import Path
import subprocess
import sys
import time
import wave

ROOT=Path(__file__).resolve().parents[1]
RATE=48000
SECONDS=5

def adb(*args,timeout=10):
    env=os.environ.copy()
    env.pop('OPENAI_API_KEY',None)
    return subprocess.check_output(['adb','-d',*args],timeout=timeout,env=env)

def save(packet,folder):
    line,sep,pcm=packet.partition(b'\n')
    status=line[:512].decode('ascii','replace').strip()
    if not sep or not status.endswith('restore=OK PCM') or len(pcm)!=RATE*SECONDS*4:
        raise RuntimeError(f'Aufnahme fehlgeschlagen. Status {status!r}, PCM-Bytes {len(pcm)}')
    print(status)
    folder.mkdir(mode=0o700,parents=True,exist_ok=True)
    path=folder/datetime.now().strftime('mic-%Y%m%d-%H%M%S-%f.wav')
    with os.fdopen(os.open(path,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600),'wb') as out:
        with wave.open(out,'wb') as wav:
            wav.setparams((2,2,RATE,0,'NONE','NONE'))
            wav.writeframes(pcm)
    print('Lokal gespeichert:',path)
    samples=array('h',pcm)
    if sys.byteorder!='little':
        samples.byteswap()
    for c in range(2):
        data=samples[c::2]
        peak=max(map(abs,data))
        dc=sum(data)/len(data)
        rms=math.sqrt(sum((x-dc)**2 for x in data)/len(data))
        levels=[]
        for i in range(SECONDS):
            part=data[i*RATE:(i+1)*RATE]
            levels.append(max(part)-min(part))
        print(f'Kanal {c+1}: Peak {peak}, RMS {rms:.1f}, Spannweite je Sekunde {levels}')
        if not rms:
            print('Kein wechselndes Signal.')
        if peak>=32767:
            print('Vollaussteuerung erreicht.')
    return path

def main():
    if (adb('get-state').strip()!=b'recovery' or
        adb('shell','getprop','ro.product.device').strip() not in (b'hero2lte',b'hero2ltexx') or
        adb('shell','id','-u').strip()!=b'0'):
        raise RuntimeError('Galaxy S7 Edge im Recovery mit Root-ADB erforderlich.')
    if b'Lucky CS47L91 Sound' not in adb('shell','cat','/proc/asound/cards'):
        raise RuntimeError('Unerwartete Soundkarte.')
    binary=ROOT/'build/audio-record'
    if not binary.exists():
        subprocess.run(['bash','audio/build.sh'],cwd=ROOT,check=True)
    target=f'/tmp/tp-mic-{os.getpid()}'
    try:
        adb('push',str(binary),target)
        adb('shell','chmod','700',target)
        print('5 Sekunden lokale Aufnahme. Erst 1 Sekunde Ruhe, dann einen Satz sprechen.')
        for i in (3,2,1):
            print(i,flush=True)
            time.sleep(1)
        print('AUFNAHME',flush=True)
        packet=adb('exec-out',target,timeout=20)
        print('ENDE',flush=True)
        save(packet,ROOT/'private/recordings')
    finally:
        adb('shell','rm','-f',target)

if __name__=='__main__':
    try:
        main()
    except (OSError,RuntimeError,subprocess.SubprocessError) as err:
        raise SystemExit(str(err))
