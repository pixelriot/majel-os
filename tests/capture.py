import os,pty,tty,time,subprocess
from unittest.mock import patch
from pathlib import Path
from screenshot import Capture
import usb_link

shot=Capture(Path('build'))
master,slave=pty.openpty()
tty.setraw(slave)
r,w=os.pipe()
os.write(w,b'/screenshot\n')
os.close(w)
with os.fdopen(r) as keyboard,patch('screenshot.Capture',return_value=shot),open('build/raw.rgba','wb') as out:
    with subprocess.Popen(['qemu-aarch64-static','build/capture-test'],stdin=slave,stdout=out) as proc:
        assert usb_link.session(master,time.monotonic()+2,keyboard,True)
        assert proc.wait(timeout=4)==0
os.close(slave)
os.close(master)
assert shot.saved
raw=Path('build/raw.rgba').read_bytes()
rgb=subprocess.check_output(['magick',str(shot.saved),'-depth','8','rgb:-'])
assert len(rgb)==1440*2560*3
for i in range(3):
    assert rgb[i::3]==raw[i::4]
for x,y,c in [(940,610,'ff4242'),(120,1005,'388bff')]:
    offset=(y*1440+x)*3
    assert rgb[offset:offset+3].hex()==c
shot.saved.replace('build/capture-test.png')
for malformed in (b'SHOT END',b'SHOT DATA FFFFFFFF0000',b'SHOT DATA A'):
    shot.feed(b'SHOT BEGIN 1440 2560')
    try:
        shot.feed(malformed)
    except ValueError:
        pass
    else:
        raise AssertionError('bad capture accepted')
print('Framebuffer PNG roundtrip PASS')
