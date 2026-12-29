#!/usr/bin/env python3
"""Live picture for Windows, as far as it runs here: port, search for the phone, window without a
screen, against the ARM64 service under QEMU. No device.  Needs pyserial and pygame-ce:
  uv run --with pyserial==3.5,pygame-ce==2.5.9,numpy,cryptography tests/live_windows.py"""
import os,pty,select,sys,tempfile,threading,time,tty,types
from pathlib import Path
os.environ['SDL_VIDEODRIVER']='dummy'
sys.argv.append('--arm')
# tests/serial.py must not stand in for pyserial.
here=sys.path.pop(0)
import serial
sys.path.insert(0,here)
import numpy as np
import m11_engine as m
import live,live_windows as w
import pygame

def refused(call,text):
    try:call()
    except (RuntimeError,SystemExit) as err:assert text in str(err),err
    else:raise AssertionError(text)

def search():
    port=lambda name,vid,pid:types.SimpleNamespace(device=name,vid=vid,pid=pid)
    real=w.list_ports.comports,w.Port
    w.Port=lambda name:name
    try:
        for ports,want in (([port('COM1',None,None),port('COM12',0x04e8,0x6860)],'COM12'),([port('COM3',0x04e8,0x685d)],None),
                           ([port('COM3',0x04e8,0x6860),port('COM4',0x04e8,0x6860)],'')):
            w.list_ports.comports=lambda:ports
            if want:assert w.Finder()()==want
            else:refused(w.Finder(),'Kein Galaxy' if want is None else 'COM3, COM4')
        assert w.Finder('COM7')()=='COM7'
    finally:w.list_ports.comports,w.Port=real
    with tempfile.TemporaryDirectory() as d:
        refused(lambda:w.signing_key(Path(d)/'lab.key'),'fehlt')
        (Path(d)/'lab.key').write_bytes(b'short');refused(lambda:w.signing_key(Path(d)/'lab.key'),'kein gültiger')
    print('Phone found by its number, several, none, missing and damaged key PASS')

class Cable:
    """Between the service and a second PTY, can be pulled out."""
    def __init__(self,host):
        self.host=host;self.near,far=pty.openpty();tty.setraw(self.near);tty.setraw(far)
        self.name=os.ttyname(far);self.far=far;self.on=True
        self.thread=threading.Thread(target=self.run,daemon=True);self.thread.start()
    def run(self):
        while self.on:
            for f in select.select([self.near,self.host],[],[],.05)[0]:
                data=os.read(f,4096);other=self.host if f==self.near else self.near
                while data:data=data[os.write(other,data):]
    def pull(self):self.on=False;self.thread.join();os.close(self.near);os.close(self.far)

def picture(root,pixels):
    data=np.zeros((2560,1440,4),np.uint8);data[...,:3]=pixels[...,::-1]
    new=root/'picture-new';new.write_bytes(data.tobytes());new.rename(root/'picture')

def window(s):
    s.ready()
    first=np.zeros((2560,1440,3),np.uint8);first[:1280]=(255,0,0);first[1280:]=(0,0,255)
    second=first.copy();second[:]=(0,255,0)
    picture(s.root,first)
    cable=[Cable(s.host)];screen=live.Screen();shown=w.Window();stop=threading.Event();steps=[]
    line=threading.Thread(target=live.keep,args=(lambda:w.Port(cable[0].name),m.KEY,screen,lambda:not stop.is_set(),lambda:shown.show(screen.half)))
    line.start()
    # Scaling rounds: 253 instead of 255.
    at=lambda y:tuple(255*(c>250) for c in shown.surface.get_at((shown.surface.get_width()//2,int(shown.surface.get_height()*y)))[:3])
    end=time.monotonic()+40
    def working():
        assert time.monotonic()<end,steps
        if not steps and at(.2)==(255,0,0) and at(.8)==(0,0,255):
            steps.append('first');cable[0].pull();picture(s.root,second)
            cable[0]=Cable(s.host)
        elif steps==['first'] and at(.2)==at(.8)==(0,255,0):
            steps.append('again');pygame.event.post(pygame.event.Event(pygame.KEYDOWN,key=pygame.K_f))
        elif steps==['first','again'] and shown.full:
            steps.append('full');pygame.event.post(pygame.event.Event(pygame.KEYDOWN,key=pygame.K_q))
        return True
    try:shown.run(working)
    finally:stop.set();line.join(10);cable[0].pull();pygame.quit()
    assert steps==['first','again','full'] and not line.is_alive()
    assert ' engine=' in s.status()
    print('Picture in the window, cable out and in, full screen, end, line clean PASS')

search()
out=Path('build/live-windows-test');out.mkdir(parents=True,exist_ok=True)
binary=m.build(out)
with tempfile.TemporaryDirectory(prefix='live-windows-') as d:
    s=m.Service(binary,d)
    try:window(s)
    finally:s.end()
