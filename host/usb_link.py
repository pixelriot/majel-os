"""One-way display text and return events over the Galaxy's dedicated ACM port."""
import os
from pathlib import Path
import select
import sys
import time
import tty

USB = Path('/sys/bus/usb/devices')
TTY = Path('/sys/class/tty')

def identity(port):
    try:
        return tuple((port/key).read_text().strip() for key in ('idVendor','idProduct','product'))
    except OSError:
        return ()

def recovery_port():
    ports=[p.resolve() for p in USB.iterdir() if identity(p)==('18d1','d001','SAMSUNG_Android')]
    if len(ports)!=1:
        raise RuntimeError('USB-Port des Galaxy im Recovery nicht eindeutig erkannt.')
    return ports[0]

def candidate(port):
    # Samsung's composite driver can retain its default product string.
    vendor,product,label=identity(port) or ('','','')
    if (vendor,product)!=('04e8','6860') or label not in ('TP-HERO2LTE','SAMSUNG_Android'):
        return None
    matches=[p for p in TTY.glob('ttyACM*') if port in p.resolve().parents]
    return matches[0] if len(matches)==1 else None

def encode(text):
    text=text.upper().replace('Ä','AE').replace('Ö','OE').replace('Ü','UE')
    text=''.join(c if c in 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 +->%./' else ' ' for c in text)
    return ' '.join(text.split())[:25]

def transmit(fd,data):
    limit=time.monotonic()+2
    while data:
        if time.monotonic()>=limit:
            raise TimeoutError("USB-Schreibzeit überschritten")
        if select.select([], [fd], [], .1)[1]:
            data=data[os.write(fd,data):]

class Port:
    """The line as host/live.py wants it, also offered by host/live_windows.py."""
    def __init__(self,fd):self.fd=fd

    def read(self,timeout,size=65536):
        """What is there, b'' after the time."""
        if not select.select([self.fd],[],[],timeout)[0]:return b''
        chunk=os.read(self.fd,size)
        if not chunk:raise RuntimeError('USB getrennt.')
        return chunk

    def write(self,data):transmit(self.fd,data)

    def close(self):os.close(self.fd)

def session(fd,deadline,keyboard,dev=False,computer=None,log=None):
    try:
        return run_session(fd,deadline,keyboard,dev,computer,log)
    except KeyboardInterrupt:
        print('Beende den Test und warte auf Recovery.',flush=True)
        transmit(fd,b'\nEXIT\n')
        return True

def run_session(fd,deadline,keyboard,dev=False,computer=None,log=None):
    from screenshot import Capture
    from voice_link import Listener
    listener=Listener(computer)
    shot=Capture()
    begin=time.monotonic()
    def report(event):
        if log is not None:
            print(f'{time.monotonic()-begin:5.1f}s  Serial  {event}',file=log,flush=True)
    attempts=0
    retry_at=0
    if computer is not None:
        dialog=computer
    elif dev:
        from dev_console import Dialog
        dialog=Dialog()
    pending=b''
    buf=b''
    ready=False
    while time.monotonic()<deadline:
        if attempts and not ready and time.monotonic()>=retry_at:
            if attempts>=5:
                report('DEV timeout')
                print('Keine Bestätigung für den Entwicklungsmodus. Warte auf Recovery.')
                return False
            attempts+=1
            report(f'DEV retry {attempts}')
            transmit(fd,b'\nDEV\n')
            retry_at=time.monotonic()+1
        if ready and dev:
            transmit(fd,listener.service())
        if ready and computer is not None:
            transmit(fd,computer.poll())
        readers=[fd]
        if ready and keyboard is not None:
            readers.append(keyboard)
        active,_,_=select.select(readers,[],[],0.25)
        if fd in active:
            chunk=os.read(fd,8192)
            if not chunk:
                break
            buf+=chunk
            while b'\n' in buf:
                line,buf=buf.split(b'\n',1)
                line=line.rstrip(b'\r')
                if ready and dev and line==b'MIC TOGGLE':
                    transmit(fd,listener.mode(not listener.active))
                    continue
                if ready and dev and line.startswith((b'VOICE ',b'ERR MIC')):
                    if line==b'VOICE LISTENING':
                        report('VOICE LISTENING')
                    elif line==b'VOICE SILENCE' or line.startswith(b'VOICE BEGIN '):
                        report('VOICE SILENCE' if line==b'VOICE SILENCE' else 'VOICE BEGIN')
                    listener.feed(line)
                    continue
                if ready and line.startswith(b'SHOT '):
                    try:
                        shot.feed(line)
                    except (ValueError,OSError) as exc:
                        shot.pixels=None
                        print('Screenshot verworfen:',exc,flush=True)
                    continue
                if line==b'TP-HERO2LTE 1' and not ready and not attempts:
                    report('HELLO')
                    print('Galaxy verbunden.',flush=True)
                    if dev:
                        # Discard any partial line left on the gadget before requesting DEV.
                        transmit(fd,b'\nDEV\n')
                        attempts=1
                        retry_at=time.monotonic()+1
                        report('DEV sent')
                        continue
                    ready=True
                    print('Text eingeben und Enter drücken (25 Zeichen).',flush=True)
                    transmit(fd,b'TEXT HELLO GALAXY\n')
                elif line==b'ACK DEV' and attempts and not ready:
                    report('ACK DEV')
                    print('Galaxy > ACK DEV – 10-Minuten-Modus bestätigt.',flush=True)
                    ready=True
                    transmit(fd,dialog.start())
                    print('MIC PASSIVE oben rechts oder /aktiv für „Computer“. /passiv oder /stop beendet aktives Zuhören.',flush=True)
                elif line.startswith((b'ACK ',b'KEY ',b'TAP',b'BUTTON ',b'ERR ')):
                    if line in (b'TAP',b'BUTTON 1',b'ACK SHOW',b'ACK EXIT',b'ACK SYSTEM',b'ERR COMMAND',
                                b'ERR ROW',b'ERR FRAME',b'ERR LINE'):
                        report(line.decode())
                    if (ready and dev and line==b'BUTTON 1'
                            and dialog.current in ('ai','home')):
                        transmit(fd,listener.start())
                    elif ready and dev:
                        transmit(fd,dialog.event(line))
                    print('Galaxy >',line.decode(errors='replace'),flush=True)
            if len(buf)>512:
                buf=b''
        if keyboard in active:
            chunk=os.read(keyboard.fileno(),4096)
            if not chunk:
                keyboard=None
            pending+=chunk
            while b'\n' in pending:
                raw,pending=pending.split(b'\n',1)
                typed=raw.decode('utf-8','replace')
                cmd=typed.strip().lower()
                if dev and cmd in ('/aktiv','/passiv','/stop','/exit'):
                    if cmd=='/aktiv':
                        transmit(fd,listener.mode(True))
                    else:
                        transmit(fd,listener.mode(False) if listener.active else listener.cancel())
                        if cmd=='/exit':
                            transmit(fd,dialog.input(typed))
                elif dev and cmd in ('/listen','/wake'):
                    transmit(fd,listener.start(wake=cmd=='/wake'))
                elif typed.strip().lower()=='/screenshot':
                    transmit(fd,b'SCREENSHOT\n')
                elif dev:
                    if typed.strip():
                        transmit(fd,listener.cancel())
                    transmit(fd,dialog.input(typed))
                elif (msg:=encode(typed)):
                    transmit(fd,b'TEXT '+msg.encode('ascii')+b'\n')
            if len(pending)>4096:
                pending=b''
    report("Session ended")
    return ready

def wifi_session(fd,deadline,log,scan=False):
    sent=False
    buf=b''
    while time.monotonic()<deadline:
        if not select.select([fd],[],[],.25)[0]:
            continue
        chunk=os.read(fd,4096)
        if not chunk:
            break
        buf+=chunk
        while b'\n' in buf:
            line,buf=buf.split(b'\n',1)
            line=line.rstrip(b'\r')
            if not sent and line==b'TP-HERO2LTE 1':
                transmit(fd,b'\nWIFI SCAN\n' if scan else b'\nWIFI TEST\n')
                sent=True
            elif sent and line.startswith(b'WIFI ') and line.isascii() and line.decode().isprintable():
                print(line.decode(),flush=True)
                print(line.decode(),file=log,flush=True)
                if line in (b'WIFI PASS',b'WIFI FAIL',b'WIFI TIMEOUT'):
                    return line==b'WIFI PASS'
        if len(buf)>512:
            buf=b''
    return False

def interact(port,dev=False,computer=None,wifi=False,join=None,interactive=False):
    deadline=time.monotonic()+85
    print('Warte auf USB am Anschluss',port.name,flush=True)
    started=time.monotonic()
    with (Path(__file__).resolve().parents[1]/'private/logs/usb-status.txt').open('w') as log:
        monitor(port,deadline,started,log,dev,computer,wifi,join,interactive)

def monitor(port,deadline,started,log,dev,computer,wifi=False,join=None,interactive=False):
    previous=None
    warned=False
    while time.monotonic()<deadline:
        node=candidate(port)
        state=(identity(port),node)
        if state!=previous:
            elapsed=time.monotonic()-started
            info=' '.join(state[0]) or 'getrennt'
            report=f'{elapsed:5.1f}s  USB {port.name}  {info}  {node.name if node else "-"}'
            print(report,flush=True)
            print(report,file=log,flush=True)
            previous=state
            if elapsed>10 and state[0][:2]==('18d1','d001'):
                print('Recovery wieder sichtbar.')
                return
        if node is None:
            time.sleep(.2)
            continue
        path=Path('/dev')/node.name
        try:
            fd=os.open(path,os.O_NOCTTY|os.O_NONBLOCK|os.O_RDWR)
        except PermissionError:
            if not warned:
                print('Keine Berechtigung für',path,flush=True)
                print('Nur während dieses Tests in einem zweiten Terminal ausführen:',flush=True)
                print(f'sudo setfacl -m u:{os.getuid()}:rw {path}',flush=True)
                warned=True
            time.sleep(.25)
            continue
        except FileNotFoundError:
            time.sleep(.25)
            continue
        try:
            device_id=os.fstat(fd).st_rdev
            if (node/'dev').read_text().strip()!=f'{os.major(device_id)}:{os.minor(device_id)}' or candidate(port)!=node:
                return
            tty.setraw(fd)
            print('Serieller Port:',path,flush=True)
            if join is not None:
                import wifi_join
                test={b'HTPS':'HTTPS-Test',b'INET':'Internettest',b'VIEW':'TLS-Anzeigetest',b'LINK':'UDP-Test'}.get(bytes(join[1:5]),'WPA2-/DHCP-Test')
                if not wifi_join.session(fd,deadline,log,join,interactive=interactive):
                    print(f'{test} nicht vollständig bestätigt. Siehe private/logs/usb-status.txt.')
                return
            if wifi:
                if not wifi_session(fd,deadline,log,scan=wifi=='scan'):
                    print('WLAN-Test ohne bestätigten Erfolg. Siehe private/logs/usb-status.txt.')
                return
            if not session(fd,deadline+(540 if dev else 0),sys.stdin if sys.stdin.isatty() else None,dev,computer,log):
                print('USB-Sitzung nicht gestartet.')
            return
        finally:
            os.close(fd)
            print(f'{time.monotonic()-started:5.1f}s  USB closed',file=log,flush=True)
    print('USB-Zeitlimit. Aktuelle Kennung:',identity(port)[:2])
