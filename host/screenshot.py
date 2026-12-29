"""Receive a lossless S7 framebuffer dump via serial or recovery ADB."""
import os
from datetime import datetime
from pathlib import Path
import struct
import subprocess
import zlib

ROOT=Path(__file__).resolve().parents[1]
WIDTH,HEIGHT=1440,2560
LIMIT=WIDTH*HEIGHT*3

def chunk(tag,data):
    return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))

def png(pixels):
    if len(pixels)!=LIMIT:
        raise ValueError('Unvollständiges Bild')
    header=struct.pack('>IIBBBBB',WIDTH,HEIGHT,8,2,0,0,0)
    stride=WIDTH*3
    rows=b''.join(b'\0'+pixels[i:i+stride] for i in range(0,LIMIT,stride))
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',header)
            +chunk(b'IDAT',zlib.compress(rows,3))+chunk(b'IEND',b''))

class Capture:
    def __init__(self,directory=ROOT/'private/screenshots'):
        self.directory=directory
        self.pixels=None
        self.saved=None

    def feed(self,line):
        if line==b'SHOT BEGIN 1440 2560':
            self.pixels=bytearray()
            return
        if self.pixels is None:
            return
        if line==b'SHOT END':
            pixels,self.pixels=self.pixels,None
            data=png(pixels)
            self.directory.mkdir(mode=0o700,parents=True,exist_ok=True)
            path=self.directory/datetime.now().strftime('galaxy-%Y%m%d-%H%M%S-%f.png')
            with os.fdopen(os.open(path,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600),'wb') as out:
                out.write(data)
            self.saved=path
            print('Screenshot gespeichert:',path,flush=True)
            return
        data=line[10:]
        if not line.startswith(b'SHOT DATA ') or not 0<len(data)<=384 or len(data)%12:
            raise ValueError('Fehlerhafter Bildblock')
        for i in range(0,len(data),12):
            n=int(data[i:i+6],16)
            rgb=bytes.fromhex(data[i+6:i+12].decode('ascii'))
            if len(rgb)!=3 or n<1 or len(self.pixels)+3*n>LIMIT:
                raise ValueError('Ungültige Bildgröße')
            self.pixels.extend(rgb*n)

def recovery():
    def adb(*args):
        return subprocess.check_output(['adb','-d',*args],timeout=20)
    if (adb('get-state').strip()!=b'recovery' or
        adb('shell','getprop','ro.product.device').strip() not in (b'hero2lte',b'hero2ltexx')):
        raise SystemExit('Im Testmodus /screenshot im laufenden Terminal verwenden.')
    remote=f'/tmp/tp-grab-{os.getpid()}'
    try:
        adb('push',str(ROOT/'build/grab'),remote)
        adb('shell','chmod','700',remote)
        packet=adb('exec-out',remote)
    finally:
        adb('shell','rm','-f',remote)
    receiver=Capture()
    for line in packet.splitlines():
        receiver.feed(line)
    if not receiver.saved:
        raise SystemExit('Kein vollständiger Framebuffer empfangen.')

if __name__=='__main__':
    recovery()
