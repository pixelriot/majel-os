"""Offline smoke test for ARM64 packaging using a purpose-built stub."""
from pathlib import Path
import subprocess as sp
import tempfile
import tarfile
import sys
sys.path.insert(0,str(Path("wifi").resolve()))
from bundle import BINARY,LIBC,LOADER,bundle,check

with tempfile.TemporaryDirectory() as work:
    base=Path(work)
    lib=base/'lib'
    lib.mkdir()
    client=base/'usr/sbin'/BINARY
    client.parent.mkdir(parents=True)
    (lib/LOADER).symlink_to('/lib/'+LIBC)
    (lib/LIBC).write_bytes(Path('build/init').read_bytes())
    stub=base/'stub.c'
    stub.write_text(r'''
void _start(void){
    static const char message[]="wpa_supplicant test fixture\nnl80211 = mock\n";
    register long n asm("x8")=64,a asm("x0")=1,b asm("x1")=(long)message,c asm("x2")=sizeof(message)-1;
    asm volatile("svc 0":"+r"(a):"r"(n),"r"(b),"r"(c):"memory");
    n=93;a=0;
    asm volatile("svc 0"::"r"(a),"r"(n));
}
''')
    sp.run(['clang','--target=aarch64-linux-gnu','-Os','-nostdlib','-static','-fuse-ld='+sys.argv[1],stub,'-o',client],check=True)
    source=base/'files.tar'
    def pack():
        with tarfile.open(source,'w') as archive:
            archive.add(lib,'lib')
            archive.add(client,'usr/sbin/'+BINARY)
    pack()
    out=base/'output'
    files=bundle(source,out)
    assert set(files)=={BINARY,LIBC}
    assert (out/'lib'/LOADER).resolve()==(out/'lib'/LIBC)
    check(out,files)
    client.write_bytes(b'wrong arch')
    pack()
    try: bundle(source,base/'bad')
    except ValueError: pass
    else: raise AssertionError('Invalid binary accepted')
    print('WPA bundle fixture PASS')
