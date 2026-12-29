import subprocess
import ssl
from unittest.mock import patch
from wifi_screen import FRAME,display

def exchange(frame,correct,interactive=False):
    key=b'0123456789abcdef'*2
    with subprocess.Popen(['qemu-aarch64-static','-L','build/wpa','build/screen-fixture'],
                          stdin=subprocess.PIPE,stdout=subprocess.PIPE) as proc:
        proc.stdin.write(bytes([127,0,0,1])+key)
        proc.stdin.flush()
        peer=proc.stdout.readline()
        assert peer.startswith(b'WIFI PEER '), (peer,proc.wait())
        address=bytes.fromhex(peer[10:].decode())
        assert address[:4]==bytes([127,0,0,1])
        result=display(address,key if correct else b'x'*32,frame=frame,_loopback=True,interactive=interactive)
        return result,proc.wait(timeout=3)

assert exchange(FRAME,True)==(True,0)
sendall=ssl.SSLSocket.sendall
def drop_receipt(sock,data):
    if data!=b'K':
        return sendall(sock,data)
with patch.object(ssl.SSLSocket,'sendall',drop_receipt):
    assert exchange(FRAME,True)==(True,19)
print('ARM64 requires host receipt PASS')
assert exchange(FRAME,False)==(False,14)
for bad in (b'EXIT',b'LISTEN',b'BAR CPU 101',b'SHOW\nCLEAR',b'TEXT INVALID\x00'):
    assert exchange(FRAME.replace(b'BAR CPU CPU',bad),True)==(False,16)
print('ARM64 TLS display, wrong PSK and invalid command tests PASS')

from wifi_screen import VIEWS
sent=[]
def track(sock,data):
    sent.append(data)
    return sendall(sock,data)
with patch.object(ssl.SSLSocket,'sendall',track):
    assert exchange(FRAME,True,True)==(True,0)
assert sent==[VIEWS[0],b'T',VIEWS[1],b'T',VIEWS[2],b'T',VIEWS[3],b'K']
with patch('wifi_screen.VIEWS',(VIEWS[0],b'CLEAR\nTITLE BAD\nLISTEN\nSHOW\n')):
    assert exchange(FRAME,True,True)==(False,16)
print('ARM64 interactive TLS and second-frame validation PASS')
