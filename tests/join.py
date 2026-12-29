import contextlib
import io
import os
import pty
import time
import tty
from unittest.mock import patch
import wifi_join as w

# Public WPA2 fixture, no real credentials.
packet=w.join_packet('IEEE','password')
assert packet==b'\nJOIN 49454545 f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e\n'
for name,pw in [('', 'a'*10),('a'*33,'b'*10),('a','123'),('a','x'*64)]:
    try:w.join_packet(name,pw)
    except RuntimeError:pass
    else:raise AssertionError()
for outcome in (b'WIFI FAIL',b'WIFI PASS',b'WIFI TIMEOUT'):
    host,device=pty.openpty()
    try:
        tty.setraw(device)
        log=io.StringIO()
        out=io.StringIO()
        data=bytearray(packet)
        transcript=b'TP-HERO2LTE 1\nTP-HERO2LTE WPA2 1\nTP-HERO2LTE WPA2 1\nWIFI '+packet.strip()+b'\n'
        os.write(device,transcript+b'WIFI WPA2 OK\nWIFI IPV4 OK\nWIFI IFF_DOWN 1\n'+outcome+b'\n')
        with contextlib.redirect_stdout(out):
            assert w.session(host,time.monotonic()+1,log,data)==(outcome==b'WIFI PASS')
        assert not any(data)
        os.set_blocking(device,False)
        assert os.read(device,1024)==packet
        for trace in (log,out):
            assert not any(field.decode() in trace.getvalue() for field in packet.split())
    finally:
        os.close(host)
        os.close(device)
print('WPA2 USB and redaction PASS')

for reply in (True,False):
    host,device=pty.openpty()
    try:
        tty.setraw(device)
        log=io.StringIO()
        data=bytearray(packet)
        w.enable_link(data)
        token=bytes(data[6:38])
        assert len(token)==32 and data[39:]==packet[6:]
        os.write(device,b'TP-HERO2LTE WPA2 1\nWIFI WPA2 OK\nWIFI IPV4 OK\n'
                 b'WIFI PEER c00002018001\nWIFI UDP SENT\nWIFI IFF_DOWN 1\nWIFI PASS\n')
        with patch.object(w,'roundtrip',return_value=reply) as exchange:
            assert w.session(host,time.monotonic()+1,log,data)==reply
            exchange.assert_called_once_with(bytes.fromhex('c00002018001'),token)
        assert not any(data) and 'c0000201' not in log.getvalue() and token.decode() not in log.getvalue()
    finally:
        os.close(host)
        os.close(device)
print('UDP response required PASS')

import wifi_screen
for ack in (True,False):
    host,device=pty.openpty()
    try:
        tty.setraw(device)
        log=io.StringIO()
        data=bytearray(packet)
        wifi_screen.enable(data)
        token=bytes(data[6:38])
        os.write(device,b'TP-HERO2LTE WPA2 1\nTP-HERO2LTE SCREEN 1\nWIFI WPA2 OK\nWIFI IPV4 OK\n'
                 b'WIFI PEER c00002018001\nWIFI SCREEN SHOWN\nWIFI IFF_DOWN 1\nWIFI PASS\n')
        with patch.object(wifi_screen,'display',return_value=ack) as display:
            assert w.session(host,time.monotonic()+1,log,data)==ack
            display.assert_called_once_with(bytes.fromhex('c00002018001'),token)
        assert not any(data) and 'c0000201' not in log.getvalue() and token.decode() not in log.getvalue()
        assert ('WIFI PASS' in log.getvalue())==ack
    finally:
        os.close(host)
        os.close(device)
print('TLS screen requires ACK PASS')

# Exercise the serial dispatch before session() wipes its mutable packet.
from pathlib import Path
from unittest.mock import MagicMock
import usb_link

for enable,label in ((None,'WPA2-/DHCP-Test'),(w.enable_link,'UDP-Test'),
                     (wifi_screen.enable,'TLS-Anzeigetest')):
    data=bytearray(packet)
    if enable:
        enable(data)
    host,device=pty.openpty()
    try:
        node=MagicMock()
        node.name='ttyFixture'
        dev=os.fstat(host).st_rdev
        (node/'dev').read_text.return_value=f'{os.major(dev)}:{os.minor(dev)}'
        hello=b'SCREEN' if enable is wifi_screen.enable else b'WPA2'
        tty.setraw(device)
        os.write(device,b'TP-HERO2LTE '+hello+b' 1\nWIFI FAIL\n')
        output=io.StringIO()
        start=time.monotonic()
        expected=bytes(data)
        with patch.object(usb_link,'candidate',return_value=node), \
             patch.object(usb_link,'identity',return_value=('04e8','6860')), \
             patch.object(os,'open',return_value=os.dup(host)), \
             patch.object(tty,'setraw'), contextlib.redirect_stdout(output):
            usb_link.monitor(Path('fixture'),start+1,start,io.StringIO(),False,None,join=data)
        os.set_blocking(device,False)
        assert os.read(device,1024)==expected and not any(data)
        assert label+' nicht vollständig bestätigt' in output.getvalue()
    finally:
        os.close(host)
        os.close(device)
print('USB monitor mutable JOIN/LINK/VIEW dispatch PASS')
