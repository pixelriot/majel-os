"""Run the actual ARM64 lease shell with network operations replaced by traces."""
import io
import os
from pathlib import Path
import pty
import subprocess
import tempfile
import time
import tty
import wifi_join

script=Path('wifi/internet-lease.sh').read_text()
assert 'route' in Path('build/dhcp/list').read_text().splitlines()
with tempfile.TemporaryDirectory() as work:
    root=Path(work)
    script=script.replace('/bin/busybox rm -f /run/lease-ready',': > lease-ready').replace('/run/lease-ready','lease-ready').replace('/bin/busybox ','echo ').replace('/run/gateway','gateway').replace('/etc/resolv.conf','resolver')
    def run(event='bound',**options):
        env=dict(interface='wlan0',ip='192.168.1.34',subnet='255.255.255.0',
                 router='192.168.1.1 192.168.1.2',dns='192.168.1.1 192.168.1.2')
        env.update(options)
        return subprocess.run(['qemu-aarch64-static','-L',str(Path('build/wpa').resolve()),
            str(Path('build/dhcp/busybox').resolve()),'sh','-c',script,'lease',event],
            env=env,cwd=root,text=True,stdout=subprocess.PIPE)
    good=run()
    assert good.returncode==0
    assert good.stdout.splitlines()==['ifconfig wlan0 192.168.1.34 netmask 255.255.255.0 up',
                                     'route add default gw 192.168.1.1 dev wlan0']
    assert (root/'gateway').exists()
    assert (root/'resolver').read_text()=='nameserver 192.168.1.1\nnameserver 192.168.1.2\n'
    assert 'ip route replace default via' in run('renew').stdout
    assert (root/'lease-ready').read_text()=='1\n'
    assert len((root/'resolver').read_text().splitlines())==2
    for case in (dict(ip=''),dict(interface='lo'),dict(router=''),dict(router='300.1.1.1'),
                 dict(dns=''),dict(dns='127.0.0.1'),dict(dns='1.2.3.4\noptions'),
                 dict(dns='1.2..3'),dict(subnet='255.255.0.0;')):
        assert run(**case).returncode!=0,case
print('ARM64 DHCP gateway and DNS validation PASS')

checks=[b'GATEWAY OK',b'DNS OK',b'TCP443 OK']
for missing in [None,*checks]:
    host,device=pty.openpty()
    try:
        tty.setraw(device)
        log=io.StringIO()
        data=bytearray(b'\nINET fixture\n')
        rows=[b'WPA2 OK',b'IPV4 OK',*checks,b'IFF_DOWN 1',b'PASS']
        os.write(device,b'TP-HERO2LTE WPA2 1\nTP-HERO2LTE INTERNET 1\n'+
                 b''.join(b'WIFI '+row+b'\n' for row in rows if row!=missing))
        assert wifi_join.session(host,time.monotonic()+1,log,data)==(missing is None)
        os.set_blocking(device,False)
        assert not any(data) and os.read(device,128)==b'\nINET fixture\n'
        assert ('WIFI PASS' in log.getvalue())==(missing is None)
    finally:
        os.close(host)
        os.close(device)
print('Internet confirmation checks PASS')

host,device=pty.openpty()
try:
    tty.setraw(device)
    log=io.StringIO()
    data=bytearray(b'\nINET fixture\n')
    os.write(device,b'TP-HERO2LTE INTERNET 1\nWIFI CLIENT READY\nWIFI STATE SCANNING\n'
             b'WIFI AUTH WRONG_KEY private\nWIFI AUTH WRONG_KEY\nWIFI AUTH TIMEOUT\n'
             b'WIFI IFF_DOWN 1\nWIFI FAIL\n')
    assert not wifi_join.session(host,time.monotonic()+1,log,data)
    assert 'WIFI STATE SCANNING\nWIFI AUTH WRONG_KEY\nWIFI AUTH TIMEOUT' in log.getvalue()
    assert 'private' not in log.getvalue() and not any(data)
finally:
    os.close(host)
    os.close(device)
print('Host WPA2 diagnostic redaction PASS')

from unittest.mock import patch
for missing in (None,b'TLS VERIFIED',b'HTTP 401'):
    host,device=pty.openpty()
    try:
        tty.setraw(device)
        log=io.StringIO()
        data=bytearray(b'\nHTPS fixture\n')
        rows=[b'WPA2 OK',b'IPV4 OK',*checks,b'TLS VERIFIED',b'HTTP 401',b'IFF_DOWN 1',b'PASS']
        os.write(device,b'TP-HERO2LTE INTERNET 1\nTP-HERO2LTE HTTPS 1\n'+
                 b''.join(b'WIFI '+row+b'\n' for row in rows if row!=missing))
        with patch.object(time,'time',return_value=1800000000):
            assert wifi_join.session(host,time.monotonic()+1,log,data)==(missing is None)
        os.set_blocking(device,False)
        assert not any(data) and os.read(device,128)==b'\nHTPS 1800000000 fixture\n'
        assert ('WIFI PASS' in log.getvalue())==(missing is None)
        assert 'fixture' not in log.getvalue()
    finally:
        os.close(host)
        os.close(device)
print('HTTPS timestamp, certificate and status checks PASS')
