"""Live picture of the Galaxy display in a window of its own, to share in a call or on a projector.
The protocol is described in boot/lab_live.h."""
import re
import shutil
import struct
import subprocess
import threading
import time
import numpy as np
from signing import package

WIDTH,HEIGHT=1440,2560
ALIVE=.5                    # seconds between two signs of life
QUIET=2.5                   # the phone sends something at least every half second
START=b'LAB LIVE 1440 2560'

class Screen:
    """The picture as the phone sends it, and at half size for the window."""
    def __init__(self):
        self.full=np.zeros((HEIGHT,WIDTH,3),np.uint8)
        self.half=np.zeros((HEIGHT//2,WIDTH//2,3),np.uint8)
        self.frames=0
        self.dark=False

    def message(self,data):
        if data==b'D':
            self.full[:]=0;self.half[:]=0
            self.dark=True;self.frames+=1
            return
        if data==b'K':return
        if len(data)<7 or data[:1]!=b'F':raise RuntimeError('Unbekannte Bilddaten.')
        areas,runs=struct.unpack_from('<HI',data,1)
        if not areas or len(data)!=7+8*areas+5*runs:raise RuntimeError('Bilddaten unvollständig.')
        place=np.frombuffer(data,'<u2',4*areas,7).reshape(-1,4).astype(int)
        x,y,w,h=place.T
        if (w<1).any() or (h<1).any() or (x+w>WIDTH).any() or (y+h>HEIGHT).any():raise RuntimeError('Bildbereich ungültig.')
        run=np.frombuffer(data,np.uint8,5*runs,7+8*areas).reshape(-1,5)
        count=run[:,0].astype(np.int64)|run[:,1].astype(np.int64)<<8
        if count.sum()!=w.sum():raise RuntimeError('Bildpunkte fehlen.')
        pixels=np.repeat(run[:,2:],count,axis=0)
        at=0
        for x,y,w,h in place.tolist():
            self.full[y:y+h,x:x+w]=pixels[at:at+w]
            at+=w
        top=int(place[:,1].min())//2;bottom=(int((place[:,1]+place[:,3]).max())+1)//2
        part=self.full[2*top:2*bottom].astype(np.uint16)
        self.half[top:bottom]=(part[0::2,0::2]+part[1::2,0::2]+part[0::2,1::2]+part[1::2,1::2]+2)>>2
        self.dark=False;self.frames+=1

class Parser:
    """Packets of the picture between ordinary text lines."""
    def __init__(self,message):
        self.buf=bytearray();self.data=bytearray();self.message=message

    def feed(self,chunk):
        """Returns the text lines that were in between."""
        self.buf+=chunk
        lines=[]
        while self.buf:
            if self.buf[0]==1:
                if len(self.buf)<4:break
                flags,size=self.buf[1],self.buf[2]|self.buf[3]<<8
                if len(self.buf)<4+size:break
                self.data+=self.buf[4:4+size];del self.buf[:4+size]
                if flags&1:
                    data,self.data=bytes(self.data),bytearray()
                    self.message(data)
                continue
            end=self.buf.find(b'\n')
            if end<0:
                if len(self.buf)>512:raise RuntimeError('Ungültige USB-Antwort.')
                break
            lines.append(bytes(self.buf[:end]).rstrip(b'\r'));del self.buf[:end+1]
        return lines

def settle(port,quiet=.3,seconds=2):
    """End a picture that may still run and drop the rest of it."""
    port.write(b'.')
    end=time.monotonic()+seconds
    while time.monotonic()<end and port.read(quiet):pass

def lines(port,seconds):
    """Byte by byte: what follows the last line may be no text any more."""
    line=b'';end=time.monotonic()+seconds
    while time.monotonic()<end:
        line+=port.read(.2,1)
        if line.endswith(b'\n'):
            yield line.strip()
            line=b''
        elif len(line)>512:raise RuntimeError('Ungültige USB-Antwort.')

def challenge(port):
    """The phone's latest nonce. A busy phone answers every question it missed."""
    for asked in range(1,6):
        port.write(b'?')
        nonce=None
        for line in lines(port,4):
            match=re.fullmatch(rb'TP-LAB [12345] (?:READY|RUNNING|LIVE) ([0-9a-f]{64})',line)
            if match:
                nonce=bytes.fromhex(match[1].decode());asked-=1
                if not asked:break
        if nonce:return nonce
    raise TimeoutError('Das Galaxy antwortet nicht.')

def begin(port,key):
    port.write(package(key,challenge(port),b'L',b'1'))
    for line in lines(port,5):
        if line==START:return
        if line.startswith((b'LAB ERROR',b'LAB DENIED',b'LAB BUSY')):
            raise RuntimeError(line.decode()+'. Das Livebild benötigt M22 und den passenden Schlüssel.')
    raise TimeoutError('Keine Bestätigung vom Galaxy.')

def follow(port,key,screen,running=lambda:True,changed=lambda:None):
    """Until running() is false. The phone also ends by itself without signs of life."""
    begin(port,key)
    heard=time.monotonic()
    def message(data):
        nonlocal heard
        heard=time.monotonic();screen.message(data);changed()
    parser=Parser(message)
    alive=0
    try:
        while running():
            if time.monotonic()>=alive:
                port.write(b'~');alive=time.monotonic()+ALIVE
            chunk=port.read(.1)
            if not chunk:
                if time.monotonic()-heard>QUIET:raise RuntimeError('Keine Bilddaten vom Galaxy.')
                continue
            if b'LAB LIVE OFF' in parser.feed(chunk):raise RuntimeError('Das Galaxy hat das Livebild beendet.')
    finally:
        # Leave a quiet line behind for the next command.
        try:settle(port)
        except (RuntimeError,OSError):pass

def keep(connect,key,screen,running,changed):
    """Follow, and again after the cable was out. The last picture stays meanwhile."""
    said=None
    def arrived():
        nonlocal said
        if said:print('Wieder verbunden.',flush=True);said=None
        changed()
    while running():
        try:
            port=connect()
            try:follow(port,key,screen,running,arrived)
            finally:port.close()
        except (RuntimeError,OSError) as err:
            if str(err)!=said and running():
                said=str(err);print(f'{said} Neuer Versuch, bis das Fenster geschlossen wird.',flush=True)
            time.sleep(.5)

class Window:
    """mpv shows the newest picture. A slow window never holds up the USB line."""
    def __init__(self,screen,command=None):
        if not command:
            if not shutil.which('mpv'):raise RuntimeError('Für das Fenster wird mpv benötigt.')
            command=['mpv','--no-config','--really-quiet','--no-terminal','--title=MAJEL OS','--force-window=immediate',
                     '--profile=low-latency','--untimed','--cache=no','--no-audio','--osc=no','--osd-level=0',
                     '--autofit=90%x90%','--background-color=#000000','--stop-screensaver=yes',
                     '--demuxer=rawvideo','--demuxer-rawvideo-w=720','--demuxer-rawvideo-h=1280',
                     '--demuxer-rawvideo-mp-format=rgb24','--demuxer-rawvideo-fps=60','-']
        self.screen=screen
        self.news=threading.Event()
        self.player=subprocess.Popen(command,stdin=subprocess.PIPE)
        self.thread=threading.Thread(target=self.write,daemon=True);self.thread.start()

    def open(self):return self.player.poll() is None

    def write(self):
        try:
            while self.open():
                # Also without news, so that the window opens and reacts.
                self.news.wait(.2);self.news.clear()
                self.player.stdin.write(self.screen.half.tobytes());self.player.stdin.flush()
        except (OSError,ValueError):pass

    def close(self):
        if self.open():self.player.terminate()
        self.player.wait()

HINT=('Das Fenster „MAJEL OS“ teilen. F: Vollbild, Q oder Strg+C: beenden.\n'
      'Alles auf dem Display ist zu sehen, auch Netzname, Antworten und Logbuch.')

def show(connect,key):
    screen=Screen();window=Window(screen)
    print(HINT)
    try:keep(connect,key,screen,window.open,window.news.set)
    except KeyboardInterrupt:pass
    finally:window.close()
