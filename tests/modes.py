import os
import pty
import subprocess
import time
import tty
import usb_link

host,device=pty.openpty()
try:
    tty.setraw(device)
    with subprocess.Popen(['qemu-aarch64-static','build/modes-test'],stdin=device) as proc:
        assert usb_link.session(host,time.monotonic()+1,None,True)
        assert proc.wait(timeout=3)==0
finally:
    os.close(host)
    os.close(device)
print('Touch mode switch and renewal PASS')
