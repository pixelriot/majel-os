import subprocess
import sys
import time
import wave
from pathlib import Path
from unittest.mock import patch
from ai_console import Computer
from voice_link import Listener

def capture(pcm):
    padded=pcm.ljust(480000*4,b'\0')
    lines=subprocess.check_output(['qemu-aarch64-static','build/voice-test'],input=padded).splitlines()
    if lines==[b'VOICE SILENCE']:
        return 0,lines
    assert lines[-1]==b'VOICE END'
    frames=int(lines[0].split()[2])
    assert len(lines)==frames//120+2
    mono=bytearray(frames*2)
    mono[::2]=padded[1:frames*4:4]
    mono[1::2]=padded[:frames*4:4]
    assert bytes.fromhex(b''.join(line[6:] for line in lines[1:-1]).decode())==mono
    return frames,lines

silence=bytes(192000)
tone=b'\x90\x01\0\0\x70\xfe\0\0'*24000
assert capture(silence)[0]==0
assert capture(tone[:38400]+silence+tone[:3840])[0]==0
assert capture(silence*6+tone)[0]==0
assert capture(silence+tone*9)[0]==480000
assert capture(silence+tone+silence[:96000]+tone)[0]==211200
frames,lines=capture(silence+tone)
assert frames==139200
if len(sys.argv)>1:
    with wave.open(sys.argv[1]) as f:
        pcm=f.readframes(240000)
    assert capture(pcm[:192000*2])[0]==0
    frames,lines=capture(pcm)
    assert 5.8<=frames/48000<=6
    print('Galaxy WAV + silence:',frames/48000,'s')
print('Speech endpoint PASS')
ui=Computer('test-only')
listener=Listener(ui)
assert listener.start()==b'LISTEN\n'
assert listener.start()==b''
listener.feed(lines[0])
listener.feed(lines[-1])
assert not listener.busy and not ui.pending

for bad in [b'VOICE SILENCE',b'VOICE BEGIN 480960',b'VOICE BEGIN',b'VOICE BEGIN 048001']:
    assert listener.start()==b'LISTEN\n'
    listener.feed(bad)
    assert not listener.busy and not ui.pending

def hex_mock(cmd,**kwargs):
    path=Path(cmd[-1])
    assert cmd[:2]==['hex','transcribe']
    with wave.open(str(path)) as f:
        assert f.getparams()[:4]==(1,2,16000,frames//3-4000)
        assert any(f.readframes(f.getnframes()))
    return 'Computer, zeig mir den Systemstatus.'

with patch('voice_link.subprocess.check_output',side_effect=hex_mock) as asr,patch('ai_console.request',return_value=('TITLE SYSTEM\nBAR CPU',100,10)) as model:
    assert listener.start()==b'LISTEN\n'
    for line in lines:listener.feed(line)
    for i in range(500):
        listener.poll()
        packet=ui.poll()
        if packet:break
        time.sleep(.01)
    assert packet==b'CLEAR\nTITLE SYSTEM\nBAR CPU CPU\nBUTTON SPEAK\nSHOW\n'
    assert model.call_args.args[1]=='Computer, zeig mir den Systemstatus.'
    assert not Path(asr.call_args.args[0][-1]).exists()
print('ARM64 PCM to voice dialog PASS')
