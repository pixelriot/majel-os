"""Local UDP exchange with the ARM64 code. No network credentials."""
import socket
import subprocess
import wifi_join

with subprocess.Popen(['qemu-aarch64-static','build/link-test'],stdout=subprocess.PIPE) as proc:
    line=proc.stdout.readline()
    assert line.startswith(b'WIFI PEER '),line
    addr=bytes.fromhex(line[10:].decode())
    assert addr[:4]==socket.inet_aton('127.0.0.1')
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as probe:
        probe.settimeout(.2)
        probe.sendto(b'HELLO GALAXY '+b'x'*32,('127.0.0.1',int.from_bytes(addr[4:],'big')))
        try:probe.recv(128)
        except TimeoutError:pass
        else:raise AssertionError('foreign token accepted')
    assert wifi_join.roundtrip(addr,b'0123456789abcdef'*2,_loopback=True)
    assert proc.wait(timeout=3)==0 and proc.stdout.read()==b'WIFI UDP SENT\n'
print('Local ARM64 UDP roundtrip PASS')
