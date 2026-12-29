#!/usr/bin/env python3
"""Local German transcription of the latest hero2lte microphone test."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import wave

ROOT=Path(__file__).resolve().parents[1]
RECORDINGS=ROOT/'private/recordings'

def latest():
    files=[f for f in RECORDINGS.glob('mic-*.wav') if not f.name.endswith('.voice.wav')]
    if not files:
        raise RuntimeError('Keine Aufnahme. Mit ./host/voice-test.py --new im Recovery aufnehmen.')
    return max(files,key=lambda f:f.stat().st_mtime_ns)

def prepare(raw):
    with wave.open(str(raw)) as wav:
        if wav.getparams()[:4]!=(2,2,48000,240000):
            raise RuntimeError('Keine fünfsekündige Galaxy-Testaufnahme.')
    out=raw.with_suffix('.voice.wav')
    with tempfile.TemporaryDirectory(dir=raw.parent) as tmp:
        target=Path(tmp)/'voice.wav'
        # Both channels carry IN1R. Filter before trimming the switch-on transient.
        subprocess.run(['sox','-R',str(raw),'-b','16',str(target),'remix','1',
                        'highpass','80','trim','0.25','rate','16000','gain','-n','-3'],check=True)
        with wave.open(str(target)) as wav:
            if wav.getparams()[:4]!=(1,2,16000,76000):
                raise RuntimeError('Unerwartetes Zielformat.')
        target.chmod(0o600)
        target.replace(out)
    return out

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--new',action='store_true',help='Im Recovery zuerst fünf Sekunden aufnehmen')
    parser.add_argument('--prepare-only',action='store_true',help='Nur WAV aufbereiten')
    args=parser.parse_args()
    os.environ.pop('OPENAI_API_KEY',None)
    if args.new:
        subprocess.run([sys.executable,str(ROOT/'host/mic-test.py')],check=True)
    out=prepare(latest())
    print('16 kHz, Mono:',out,flush=True)
    if not args.prepare_only:
        subprocess.run(['hex','transcribe','--model','parakeet_v3','--language','de',str(out)],check=True)

if __name__=='__main__':
    try:
        main()
    except subprocess.CalledProcessError as e:
        sys.exit(e.returncode)
    except (OSError,RuntimeError,wave.Error) as e:
        raise SystemExit(str(e))
