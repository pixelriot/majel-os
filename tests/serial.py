import os,pty,subprocess,io,time,contextlib,tty,tempfile
from pathlib import Path
import usb_link as u

assert u.encode('Grüße vom PC!')=='GRUESSE VOM PC'
assert len(u.encode('a'*35))==25
with tempfile.TemporaryDirectory() as tmp:
    base=Path(tmp)
    u.TTY=base/'tty'
    u.TTY.mkdir()
    port=base/'1-1.3.2'
    port.mkdir()
    other=base/'3-3'
    other.mkdir()
    (u.TTY/'ttyACM0').symlink_to(other)
    for k,v in zip(('idVendor','idProduct','product'),('04e8','6860','TP-HERO2LTE')):
        (port/k).write_text(v)
    assert u.candidate(port) is None
    (port/'ttyACM1').mkdir()
    (u.TTY/'ttyACM1').symlink_to(port/'ttyACM1')
    assert u.candidate(port).name=='ttyACM1'
    (port/'product').write_text('SAMSUNG_Android\n')
    assert u.candidate(port).name=='ttyACM1'
    (port/'idVendor').write_text('18d1')
    (port/'idProduct').write_text('d001')
    assert u.candidate(port) is None
    (port/'idVendor').write_text('04e8')
    (port/'idProduct').write_text('6860')
    (u.TTY/'ttyACM2').symlink_to(port/'ttyACM1')
    assert u.candidate(port) is None

master,slave=pty.openpty()
tty.setraw(slave)
with subprocess.Popen(['qemu-aarch64-static','build/serial-test'],stdin=slave) as proc:
    capture=io.StringIO()
    with contextlib.redirect_stdout(capture):
        assert u.session(master,time.monotonic()+1,None)
    assert proc.wait(timeout=3)==0
    print(capture.getvalue())
    for line in ['ACK TEXT','KEY UP','KEY DOWN','TAP']:
        assert line in capture.getvalue()
os.close(slave)
os.close(master)

from dev_console import Dialog
dialog=Dialog()
assert dialog.input('CLEAR')==b''
for row in ['title Test', 'text Grüße', 'bar CPU 42', 'graph POWER 1 4 2', 'button System']:
    assert dialog.input(row)==b''
assert dialog.input('SHOW')==b'CLEAR\nTITLE TEST\nTEXT GRUESSE\nBAR CPU 42\nGRAPH POWER 1 4 2\nBUTTON SYSTEM\nSHOW\n'
assert dialog.input('/exit')==b'EXIT\n'
master,slave=pty.openpty()
tty.setraw(slave)
with open('build/panels.rgba','wb') as out, subprocess.Popen(
        ['qemu-aarch64-static','build/panel-test'],stdin=slave,stdout=out) as proc:
    capture=io.StringIO()
    with contextlib.redirect_stdout(capture):
        assert u.session(master,time.monotonic()+1.5,None,True)
    assert proc.wait(timeout=4)==0
    print(capture.getvalue())
    for line in ['ACK DEV','ACK SHOW','ERR FRAME','BUTTON 1','ACK EXIT']:
        assert line in capture.getvalue()
os.close(slave)
os.close(master)

# Simulate a dropped first DEV and a duplicate ACK. No view or prompt before ACK.
import threading,select
master,slave=pty.openpty()
tty.setraw(slave)
trace=io.StringIO()
attempts=[]
def peer():
    os.write(slave,b'TP-HERO2LTE 1\n')
    end=time.monotonic()+2
    buf=b''
    while time.monotonic()<end:
        if not select.select([slave],[],[],.1)[0]:
            continue
        buf+=os.read(slave,2048)
        while b'\n' in buf:
            line,buf=buf.split(b'\n',1)
            if not line: continue
            attempts.append(line)
            if attempts==[b'DEV',b'DEV']:
                os.write(slave,b'ACK DEV\nACK DEV\n')
            if line==b'SHOW':
                os.write(slave,b'ACK SHOW\n')
thread=threading.Thread(target=peer)
thread.start()
assert u.session(master,time.monotonic()+2,None,True,log=trace)
thread.join()
assert attempts[:3]==[b'DEV',b'DEV',b'CLEAR'] and attempts.count(b'SHOW')==1
assert 'DEV retry 2' in trace.getvalue() and 'ACK SHOW' in trace.getvalue()
os.close(slave)
os.close(master)
print('DEV retry PASS')
from unittest.mock import patch
with patch('usb_link.run_session',side_effect=KeyboardInterrupt),patch('usb_link.transmit') as tx:
    assert u.session(123,1,None,True)
    tx.assert_called_once_with(123,b'\nEXIT\n')
print('Ctrl-C exit PASS')

# Simulate two real-scale sec_ts taps with an AI view and the real USB host loop.
from ai_console import Computer
computer=Computer('test-only')
computer.complete(('TITLE SYSTEM\nBAR CPU',0,0))
trace=io.StringIO()
master,slave=pty.openpty()
tty.setraw(slave)
with subprocess.Popen(['qemu-aarch64-static','build/touch-test'],stdin=slave) as proc:
    assert u.session(master,time.monotonic()+1,None,True,computer,trace)
    assert proc.wait(timeout=3)==0
os.close(slave)
os.close(master)
events=[entry.split('Serial  ')[1] for entry in trace.getvalue().splitlines()]
assert events.count('TAP')==events.count('BUTTON 1')==events.count('VOICE LISTENING')==1,events
assert events.index('TAP')<events.index('BUTTON 1')<events.index('VOICE LISTENING')
print('Touch to LISTEN PASS')

for scan,status in ((False,b'PASS'),(True,b'PASS'),(True,b'FAIL'),(True,b'TIMEOUT')):
    master,slave=pty.openpty()
    tty.setraw(slave)
    trace=io.StringIO()
    os.write(slave,b'WIFI PASS\nTP-HERO2LTE 1\nTP-HERO2LTE 1\nWIFI START\nWIFI '+status+b'\n')
    assert u.wifi_session(master,time.monotonic()+1,trace,scan)==(status==b'PASS')
    os.set_blocking(slave,False)
    assert os.read(slave,1024)==(b'\nWIFI SCAN\n' if scan else b'\nWIFI TEST\n')
    assert trace.getvalue()=='WIFI START\nWIFI '+status.decode()+'\n'
    os.close(slave)
    os.close(master)
print('Wi-Fi serial handshake PASS')
