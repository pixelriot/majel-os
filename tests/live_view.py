#!/usr/bin/env python3
"""Live picture: ARM64 service under QEMU over a PTY, own test key, a file
instead of the display. No device.  Prints the pictures per second of the simulation.
  python3 tests/live_view.py"""
import os,subprocess as sp,sys,tempfile,time
from pathlib import Path
sys.argv.append('--arm')
sys.path[:0]=[str(Path(__file__).resolve().parent)]
import numpy as np
import m11_engine as m
from m11_engine import KEY,Service,lab
import live
from usb_link import Port

class Watch:
    def __init__(self,s,screen=None):self.s,self.screen=s,screen or live.Screen()
    def until(self,test,what,seconds=15,after=None):
        """Follow the picture until test() holds."""
        end=time.monotonic()+seconds;state={'met':False,'after':after}
        def running():
            if state['after'] and self.screen.frames:
                state['after']();state['after']=None;return True
            state['met']=test()
            return not state['met'] and time.monotonic()<end
        live.follow(Port(self.s.host),KEY,self.screen,running)
        assert state['met'],what

def picture(root,pixels):
    data=np.zeros((2560,1440,4),np.uint8);data[...,:3]=pixels[...,::-1]
    new=root/'picture-new';new.write_bytes(data.tobytes());new.rename(root/'picture')

def decoder():
    def packet(data,last=1):return bytes([1,last])+len(data).to_bytes(2,'little')+data
    s=live.Screen();p=live.Parser(s.message)
    one=b'F'+bytes([1,0,2,0,0,0])+b''.join(v.to_bytes(2,'little') for v in (10,20,5,3))+bytes([2,0,255,0,1,3,0,1,2,3])
    raw=b'LAB NOTE\n'+packet(one[:9],0)+b'LAB LIVE OFF\n'+packet(one[9:])
    lines=[]
    for i in range(len(raw)):lines+=p.feed(raw[i:i+1])                 # any split, text between two packets
    assert lines==[b'LAB NOTE',b'LAB LIVE OFF'] and s.frames==1
    want=np.zeros_like(s.full);want[20:23,10:12]=(255,0,1);want[20:23,12:15]=(1,2,3)
    assert (s.full==want).all()
    s.message(b'D');assert s.dark and not s.full.any() and not s.half.any()
    for bad in (b'',b'X',one[:-1],one+b'0',one[:7]+b'\xff\xff'+one[9:],one[:15]+bytes([9])+one[16:]):
        try:s.message(bad)
        except RuntimeError:continue
        raise AssertionError(bad)
    print('Decoder: any split, lines in between, dark, damaged data refused PASS')

def children(s):
    out=sp.run(['pgrep','-P',str(s.p.pid)],stdout=sp.PIPE,text=True).stdout.split()
    return [int(x) for x in out]

def service(s):
    s.ready()
    rng=np.random.default_rng(3)
    first=np.zeros((2560,1440,3),np.uint8);first[300:900]=(16,32,48);first[1000:1010]=rng.integers(0,256,(10,1440,3))
    picture(s.root,first)
    try:live.begin(Port(s.host),lab.Ed25519PrivateKey.generate());raise AssertionError('unsigned')
    except RuntimeError as err:assert 'LAB DENIED' in str(err)
    assert not children(s)
    w=Watch(s)
    w.until(lambda:w.screen.frames and (w.screen.full==first).all(),'first picture')
    live_lines=lambda:[l for l in s.lines() if l.startswith('LIVE ')]
    assert live_lines()==['LIVE ON','LIVE OFF'],live_lines()
    s.until(lambda:not children(s),'process ended')
    assert ' engine=' in s.status()                              # the line is clean again
    print('Signed start, exact picture, mark on and off, line clean afterwards PASS')
    # Changes: small, whole and none.
    second=first.copy();second[1500:1700,200:260]=(255,120,0);second[2559,1439]=(1,1,1);second[0,0]=(9,9,9)
    third=255-second
    w=Watch(s);sizes=[];message=w.screen.message
    w.screen.message=lambda data:(data!=b'K' and sizes.append(len(data)),message(data))
    w.until(lambda:(w.screen.full==second).all(),'small change',after=lambda:picture(s.root,second))
    assert sizes[-1]<300 and len(sizes)==2,sizes
    w=Watch(s);w.until(lambda:(w.screen.full==third).all(),'whole change',after=lambda:picture(s.root,third))
    print(f'Changes only: {sizes[1]} of {sizes[0]} bytes for a small one, whole picture exact PASS')
    # Dark: a sign, no picture. Light again: whole picture.
    w=Watch(s);seen=[]
    def running():
        if w.screen.frames and not seen:s.tap(59);seen.append('off')
        elif w.screen.dark and seen==['off']:
            assert not w.screen.full.any();picture(s.root,second);time.sleep(.3);seen.append('dark')
        elif seen==['off','dark']:s.tap(59);seen.append('on')
        return not (len(seen)==3 and (w.screen.full==second).all())
    end=time.monotonic()+15
    live.follow(Port(s.host),KEY,w.screen,lambda:running() and time.monotonic()<end)
    assert seen==['off','dark','on'] and (w.screen.full==second).all(),seen
    print('Dark display: nothing read, whole picture with the light PASS')
    # The computer goes silent: ends by itself, the next command works.
    live.begin(Port(s.host),KEY);assert children(s)
    t=time.monotonic()
    while children(s) and time.monotonic()<t+8:
        try:os.set_blocking(s.host,False);os.read(s.host,65536)
        except BlockingIOError:time.sleep(.05)
        finally:os.set_blocking(s.host,True)
    assert 2<time.monotonic()-t<6 and live_lines()[-1]=='LIVE OFF'
    time.sleep(.3)
    os.set_blocking(s.host,False)
    try:
        while os.read(s.host,65536):pass
    except BlockingIOError:pass
    os.set_blocking(s.host,True)
    assert ' engine=' in s.status()
    # Killed process: named, off, service goes on.
    w=Watch(s)
    try:w.until(lambda:False,'never',after=lambda:[os.kill(p,9) for p in children(s)]);raise AssertionError()
    except RuntimeError as err:assert 'beendet' in str(err)
    assert ' engine=' in s.status() and not children(s)
    print('Silent computer, killed process: off by itself, service goes on PASS')
    # The computer stands still for longer than the phone waits, then goes on.
    w=Watch(s);t=time.monotonic();stood=[]
    def stand():
        if w.screen.frames and not stood:
            for k in range(12):picture(s.root,rng.integers(0,256,(2560,1440,3),np.uint8) if k<2 else first);time.sleep(.4)
            stood.append(1)
        return time.monotonic()<t+25
    try:live.follow(Port(s.host),KEY,w.screen,stand);raise AssertionError('end not noticed')
    except RuntimeError:pass
    assert stood and not children(s) and ' engine=' in s.status()
    w=Watch(s);w.until(lambda:(w.screen.full==first).all(),'picture after the pause')
    print('Computer stands still: end noticed, picture again after a new start PASS')
    # A recording next to it, and leaving into recovery while it runs.
    w=Watch(s);s.put('stt-mode')
    s.text_only('Neben dem Bild')
    w.until(lambda:s.lines()[-1:] and any('NEBEN DEM BILD' in l for l in s.lines()),'answer while live')
    live.begin(Port(s.host),KEY);s.p.terminate();s.p.wait();time.sleep(.3)
    assert not sp.run(['pgrep','-f',str(s.root)],stdout=sp.PIPE,text=True).stdout.split()
    print('Transcription beside it, end of the service ends it PASS')

def race():
    exe=Path('build/live-test/race');exe.parent.mkdir(parents=True,exist_ok=True)
    sp.run(['cc','-O2','-Wall','-Werror','tests/live_race.c','-o',exe],check=True)
    screen=live.Screen();colors=set();torn=[]
    def message(data):
        screen.message(data)
        f=screen.full;rest=np.concatenate((f[:240:40,::90],f[1760:2000:40,::90],f[2100:2290:40,::90],f[2410::40,::90])).reshape(-1,3)
        if (rest!=rest[0]).any():torn.append(screen.frames)
        colors.add(tuple(rest[0].tolist()))
    p=sp.Popen([exe],stdout=sp.PIPE);parser=live.Parser(message)
    while chunk:=p.stdout.read1(1<<20):parser.feed(chunk)
    assert p.wait()==0
    assert not torn and (0,0,0) not in colors and len(colors)>20,(torn[:9],len(colors))
    final=np.fromfile('build/live-test/final',np.uint8).reshape(2560,1440,4)[...,2::-1]
    assert (screen.full==final).all(),np.argwhere((screen.full!=final).any(2))[:5]
    assert (final[2300]==(0,0,0x99)).all() and len(np.unique(final[300:1740].reshape(-1,3),axis=0))>5
    # Two parts far apart right after a whole picture: the rows between them stay.
    parts=live.Screen();p=sp.Popen([exe],stdout=sp.PIPE,env={**os.environ,'PARTS':'1'});parser=live.Parser(parts.message)
    while chunk:=p.stdout.read1(1<<20):parser.feed(chunk)
    final=np.fromfile('build/live-test/final',np.uint8).reshape(2560,1440,4)[...,2::-1]
    assert p.wait()==0 and (parts.full==final).all()
    print(f'Drawing and reading at once: {screen.frames} pictures, none half drawn, last one complete PASS')

decoder()
race()
out=Path('build/live-test');out.mkdir(parents=True,exist_ok=True)
binary=m.build(out)
with tempfile.TemporaryDirectory(prefix='live-') as d:
    s=Service(binary,d)
    try:service(s)
    finally:s.end()
