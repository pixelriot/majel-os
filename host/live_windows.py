"""Live picture of the Galaxy display on Windows: serial port and window. Protocol: live.py.
Runs from the folder that host/build-live-windows.py puts together."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import threading
import time
os.environ['PYGAME_HIDE_SUPPORT_PROMPT']='1'
import pygame
import serial
from serial.tools import list_ports
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
import live

GALAXY=(0x04e8,0x6860)
STEP=.002                   # seconds between two looks at the line

class Port:
    def __init__(self,name):
        try:self.line=serial.Serial(name,115200,timeout=0,write_timeout=2)
        except serial.SerialException as err:
            if 'PermissionError' in str(err):raise RuntimeError(f'{name} ist belegt. Läuft das Livebild schon in einem anderen Fenster?') from err
            raise RuntimeError(f'{name} lässt sich nicht öffnen.') from err
        try:
            if os.name=='nt':self.line.set_buffer_size(rx_size=1<<20)
            live.settle(self,.5,5)
        except BaseException:
            self.line.close();raise

    def read(self,timeout,size=65536):
        end=time.monotonic()+timeout
        while True:
            # Only what is there already: how a read reports its timeout differs between systems.
            try:data=self.line.read(size)
            except serial.SerialException as err:raise RuntimeError('USB getrennt.') from err
            if data or time.monotonic()>=end:return data
            time.sleep(STEP)

    def write(self,data):
        try:self.line.write(data)
        except serial.SerialException as err:raise RuntimeError('USB getrennt.') from err

    def close(self):self.line.close()

def devices():
    """What Windows itself says about the phone, for the case that no port appears."""
    if os.name!='nt':return ''
    ask=("[Console]::OutputEncoding=[Text.Encoding]::UTF8; Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'USB\\VID_04E8*' | "
         "ForEach-Object { '  ' + $_.Status + ' | ' + $_.Class + ' | ' + $_.FriendlyName }")
    try:return subprocess.run(['powershell','-NoProfile','-Command',ask],capture_output=True,encoding='utf-8',errors='replace',
                              timeout=20,creationflags=0x08000000).stdout.strip('\r\n')
    except (OSError,subprocess.SubprocessError):return ''

class Finder:
    def __init__(self,name=None):self.name=name;self.since=time.monotonic();self.helped=False

    def __call__(self):
        found=[self.name] if self.name else [p.device for p in list_ports.comports() if (p.vid,p.pid)==GALAXY]
        if len(found)==1:
            self.since=time.monotonic()
            return Port(found[0])
        if found:raise RuntimeError('Mehrere passende Geräte: '+', '.join(found)+'. Eines mit --port wählen.')
        if not self.helped and time.monotonic()-self.since>8:
            self.helped=True;seen=devices()
            if seen:print('Windows sieht das Galaxy, aber keinen COM-Port dafür:\n'+seen+'\nSiehe LIES MICH.txt, Abschnitt „Kein COM-Port“.',flush=True)
            else:print('Windows sieht kein Galaxy. Läuft MAJEL OS, und ist es ein USB-Datenkabel?',flush=True)
        raise RuntimeError('Kein Galaxy gefunden.')

def signing_key(path):
    try:return Ed25519PrivateKey.from_private_bytes(path.read_bytes())
    except FileNotFoundError:raise SystemExit(f'Der Schlüssel fehlt. lab.key hierhin kopieren:\n  {path}') from None
    except ValueError:raise SystemExit(f'Das ist kein gültiger Schlüssel: {path}') from None

class Window:
    """Drawn in the main thread. Moving the window on Windows stops that thread,
    therefore the USB line has one of its own."""
    def __init__(self):
        if os.name=='nt':
            import ctypes
            ctypes.windll.user32.SetProcessDPIAware()
        pygame.display.init()
        height=int(pygame.display.get_desktop_sizes()[0][1]*.85)
        self.size=(height*9//16,height)
        self.full=False;self.picture=None;self.news=threading.Event()
        pygame.display.set_caption('MAJEL OS')
        self.mode()

    def mode(self):
        self.surface=pygame.display.set_mode((0,0) if self.full else self.size,pygame.FULLSCREEN if self.full else pygame.RESIZABLE)
        pygame.mouse.set_visible(not self.full)
        self.news.set()

    def show(self,half):
        # A copy, so that a later change never mixes into the picture being drawn.
        self.picture=half.tobytes();self.news.set()

    def draw(self):
        self.surface.fill((0,0,0))
        if self.picture:
            image=pygame.image.frombuffer(self.picture,(live.WIDTH//2,live.HEIGHT//2),'RGB')
            wide,high=self.surface.get_size()
            scale=min(wide/image.get_width(),high/image.get_height())
            size=max(1,round(image.get_width()*scale)),max(1,round(image.get_height()*scale))
            self.surface.blit(pygame.transform.smoothscale(image,size),((wide-size[0])//2,(high-size[1])//2))
        pygame.display.flip()

    def run(self,working):
        """Until the window is closed."""
        clock=pygame.time.Clock()
        while working():
            for event in pygame.event.get():
                if event.type==pygame.QUIT:return
                if event.type==pygame.KEYDOWN:
                    if event.key==pygame.K_q:return
                    if event.key==pygame.K_f or (event.key==pygame.K_ESCAPE and self.full):
                        self.full=not self.full;self.mode()
                if event.type==pygame.VIDEORESIZE and not self.full:self.size=event.size
                if event.type in (pygame.VIDEORESIZE,pygame.VIDEOEXPOSE):
                    self.surface=pygame.display.get_surface();self.news.set()
            if self.news.is_set():self.news.clear();self.draw()
            clock.tick(60)

def calm_console():
    """A click into the console would select text there and hold up every print."""
    if os.name!='nt':return
    import ctypes
    from ctypes import wintypes
    system=ctypes.windll.kernel32
    system.GetStdHandle.restype=wintypes.HANDLE
    handle=wintypes.HANDLE(system.GetStdHandle(-10));mode=wintypes.DWORD()
    if system.GetConsoleMode(handle,ctypes.byref(mode)):system.SetConsoleMode(handle,mode.value&~0x40|0x80)

def main():
    parser=argparse.ArgumentParser(description='Livebild des Galaxy in einem Fenster.')
    parser.add_argument('--port',help='COM-Port, falls er nicht von selbst gefunden wird, etwa COM5')
    parser.add_argument('--key',type=Path,default=Path(__file__).resolve().parent.parent/'lab.key')
    args=parser.parse_args()
    key=signing_key(args.key)
    calm_console()
    screen=live.Screen();window=Window();stop=threading.Event()
    print(live.HINT,flush=True)
    line=threading.Thread(target=live.keep,daemon=True,args=(
        Finder(args.port),key,screen,lambda:not stop.is_set(),lambda:window.show(screen.half)))
    line.start()
    try:window.run(line.is_alive)
    except KeyboardInterrupt:pass
    finally:
        # The window goes at once, the line may still wait for an answer.
        stopped=not line.is_alive()
        pygame.quit();stop.set();line.join(8)
    if stopped:raise SystemExit('Das Livebild wurde durch einen Fehler beendet, siehe oben.')

if __name__=='__main__':main()
