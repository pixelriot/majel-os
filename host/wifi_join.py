"""One WPA2-Personal test. No credential files, arguments or console echo."""
import getpass
import hashlib
import os
import re
import resource
import secrets
import socket
import select
import sys
import time
import warnings

from usb_link import transmit


def join_packet(ssid,password):
    name=ssid.encode()
    if not 1<=len(name)<=32:
        raise RuntimeError('SSID muss 1 bis 32 UTF-8-Bytes lang sein.')
    if re.fullmatch('[0-9a-fA-F]{64}',password):
        psk=password.lower()
    elif 8<=len(password.encode())<=63:
        psk=hashlib.pbkdf2_hmac('sha1',password.encode(),name,4096,32).hex()
    else:
        raise RuntimeError('WPA2 benötigt 8 bis 63 Bytes Passwort oder 64 Hexzeichen.')
    return bytearray(f'\nJOIN {name.hex()} {psk}\n','ascii')


def prompt():
    if not sys.stdin.isatty():
        raise RuntimeError('Bitte join in einem interaktiven Terminal starten.')
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    with warnings.catch_warnings():
        warnings.simplefilter('error',getpass.GetPassWarning)
        try:
            ssid=getpass.getpass('WLAN-Name / SSID (verdeckt): ')
            return join_packet(ssid,getpass.getpass('WPA2-Passwort (verdeckt): '))
        except (getpass.GetPassWarning,EOFError) as err:
            raise RuntimeError('Keine sichere Eingabe möglich.') from err


def wipe(packet):
    packet[:]=bytes(len(packet))


# Never log arbitrary device output. A serial echo could contain the whole key.
ALLOWED=re.compile(rb'WIFI (?:REUSED|START|CLIENT READY|WPA2 OK|IPV4 OK|PASS|FAIL|TIMEOUT|'
                   rb'STATE (?:SCANNING|AUTHENTICATING|ASSOCIATING|ASSOCIATED|4WAY_HANDSHAKE|GROUP_HANDSHAKE|DISCONNECTED|INACTIVE)|'
                   rb'AUTH (?:WRONG_KEY|TEMP_DISABLED|NOT_FOUND|SCAN_FAILED|REJECTED|ASSOC_REJECTED|DISCONNECTED)|'
                   rb'TLS (?:VERIFIED|(?:CONFIG|DATE|HOST|CHAIN|HANDSHAKE) FAIL)|'
                   rb'HTTP (?:200|401|403|404|429|UNEXPECTED|IO FAIL)|API (?:INVALID|INPUT)|CLOCK FAIL|'
                   rb'(?:GATEWAY|TCP443) (?:OK|FAIL)|DNS (?:OK|CONFIG FAIL|FAIL|NONPUBLIC)|'
                   rb'INTERNET (?:TIMEOUT|ERROR|EXIT -?[0-9]{1,10})|'
                   rb'SCREEN SHOWN|SCREEN TIMEOUT|SCREEN EXIT -?[0-9]{1,10}|UDP SENT|UDP FAIL|UDP SOCKET -?[0-9]{1,10}|ALREADY UP - SKIP|(?:AUTH|CTRL|DHCP) TIMEOUT|(?:CONFIG|CTRL) ERROR|'
                   rb'(?:SOCKET|GET|UP|IFF_UP|DOWN|IFF_DOWN|CONFIG|SPAWN|CLONE|WAIT|'
                   rb'SUPPLICANT EXIT|DHCP EXIT|DHCP SPAWN|NO IPV4) -?[0-9]{1,10})')


def enable_link(packet):
    packet[:6]=b'\nLINK '+secrets.token_hex(16).encode()+b' '


def roundtrip(address,token,*,_loopback=False):
    # Only send to the directly attached network. UDP connect filters replies
    # to the exact address and temporary port announced by the Galaxy.
    peer=socket.inet_ntoa(address[:4]),int.from_bytes(address[4:],'big')
    if address[0]==0 or (address[0]==127 and not _loopback) or address[0]>=224 or peer[1]<1024:
        return False
    try:
        with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
            sock.setsockopt(socket.SOL_SOCKET,socket.SO_DONTROUTE,1)
            sock.settimeout(.45)
            sock.connect(peer)
            for _ in range(10):
                sock.send(b'HELLO GALAXY '+token)
                try:
                    if sock.recv(128)==b'HELLO HOST '+token:
                        return True
                except TimeoutError:
                    pass
    except OSError as err:
        print(f'UDP-Verbindung fehlgeschlagen (errno {err.errno}).',flush=True)
    return False


def session(fd,deadline,log,packet,*,interactive=False):
    https=packet.startswith(b'\nHTPS ')
    internet=https or packet.startswith(b'\nINET ')
    screen=packet.startswith(b'\nVIEW ')
    if screen:
        import wifi_screen
    hello=b'TP-HERO2LTE SCREEN 1' if screen else b'TP-HERO2LTE WPA2 1'
    required={b'WIFI WPA2 OK',b'WIFI IPV4 OK',b'WIFI IFF_DOWN 1'}
    if internet:
        hello=b'TP-HERO2LTE INTERNET 1'
        required.update((b'WIFI GATEWAY OK',b'WIFI DNS OK',b'WIFI TCP443 OK'))
    if https:
        hello=b'TP-HERO2LTE HTTPS 1'
        required.update((b'WIFI TLS VERIFIED',b'WIFI HTTP 401'))
    confirmation=b'WIFI SCREEN SHOWN' if screen else b'WIFI UDP SENT'
    token=bytes(packet[6:38]) if screen or packet.startswith(b'\nLINK ') else None
    checked=False
    received=False
    sent=False
    buf=b''
    milestones=set()
    try:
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
                if not sent and line==hello:
                    if https:
                        packet[6:6]=f'{int(time.time())} '.encode('ascii')
                    transmit(fd,packet)
                    wipe(packet)
                    sent=True
                    deadline=time.monotonic()+(125 if screen else 95 if internet else 60)
                elif (sent and token and not checked and b'WIFI IPV4 OK' in milestones
                      and re.fullmatch(rb'WIFI PEER [0-9a-f]{12}',line)):
                    checked=True
                    address=bytes.fromhex(line[10:].decode())
                    if screen:
                        received=wifi_screen.display(address,token,interactive=True) if interactive else wifi_screen.display(address,token)
                        summary='WIFI TLS ACK SHOW' if received else 'WIFI TLS NO ACK'
                    else:
                        received=roundtrip(address,token)
                        summary='WIFI UDP REPLY OK' if received else 'WIFI UDP NO REPLY'
                    print(summary,flush=True)
                    print(summary,file=log,flush=True)
                elif sent and ALLOWED.fullmatch(line):
                    if screen and line==f'WIFI SCREEN EXIT {20 << 8}'.encode():
                        print('Touchscreen nicht lesbar.',flush=True)
                    if screen and line==f'WIFI SCREEN EXIT {21 << 8}'.encode():
                        print('Kein Tipp innerhalb von 12 Sekunden.',flush=True)
                    if screen and line==f'WIFI SCREEN EXIT {19 << 8}'.encode():  # waitpid status
                        print('Galaxy hat ACK SHOW gesendet, aber keine gültige Empfangsbestätigung erhalten.',flush=True)
                    if line==b'WIFI PASS' and (not required<=milestones or (token and not (received and confirmation in milestones))):
                        line=b'WIFI FAIL'
                    print(line.decode(),flush=True)
                    print(line.decode(),file=log,flush=True)
                    milestones.add(line)
                    if line in (b'WIFI PASS',b'WIFI FAIL',b'WIFI TIMEOUT'):
                        return line==b'WIFI PASS'
            if len(buf)>512:
                return False
        return False
    finally:
        wipe(packet)
