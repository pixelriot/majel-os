"""Select wpa_supplicant and its shared objects, with no tar extraction on the host."""
import gzip
import hashlib
import os
from pathlib import Path
import posixpath
import re
import subprocess
import sys
import tarfile

LOADER='ld-musl-aarch64.so.1'
BINARY='wpa_supplicant'
LIBC='libc.musl-aarch64.so.1'

def lookup(archive, paths):
    for path in paths:
        for _ in range(10):
            try:
                entry=archive.getmember(path)
            except KeyError:
                break
            if entry.issym() or entry.islnk():
                base=posixpath.dirname(path) if entry.issym() else ''
                path=posixpath.normpath(posixpath.join(base,entry.linkname)).lstrip('/')
                continue
            if entry.isfile() and 0<entry.size<=24*1024*1024:
                return archive.extractfile(entry).read()
            break
    raise ValueError(f'Fehlende oder ungültige Datei {paths}')

def bundle(source,root):
    root.mkdir(mode=0o700)
    for name in ('lib','sbin'):
        (root/name).mkdir()
    todo=[BINARY,LIBC]
    copied={}
    with tarfile.open(source,'r:') as archive:
        while todo:
            name=todo.pop()
            if name in copied:
                continue
            if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.+-]*',name):
                raise ValueError('Ungültiger Bibliotheksname')
            dirs=('sbin','usr/sbin','usr/bin','bin') if name==BINARY else ('lib','usr/lib')
            data=lookup(archive,[f'{d}/{name}' for d in dirs])
            if data[:6]!=b'\x7fELF\x02\x01' or data[18:20]!=b'\xb7\x00':
                raise ValueError(f'{name} ist kein ARM64-ELF')
            path=root/dirs[0]/name
            path.write_bytes(data)
            path.chmod(0o755)
            info=subprocess.check_output(['readelf','-dW',path],text=True,env={'LC_ALL':'C','PATH':os.defpath})
            todo.extend(re.findall(r'\(NEEDED\).*?\[([^]]+)\]',info))
            copied[name]=path
        if lookup(archive,['lib/'+LOADER])!=(root/'lib'/LIBC).read_bytes():
            raise ValueError('Unerwarteter musl-Loader')
    (root/'lib'/LOADER).symlink_to(LIBC)
    manifest=''.join(f'{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(root)}\n'
                     for p in sorted(copied.values()))
    (root/'SHA256SUMS').write_text(manifest)
    return copied

def check(root,files):
    cmd=['qemu-aarch64-static','-L',str(root),str(files[BINARY])]
    env={'LC_ALL':'C','PATH':os.defpath}
    def run(arg):
        return subprocess.check_output(cmd+[arg],stderr=subprocess.STDOUT,text=True,env=env,timeout=15)
    version=run('-v').splitlines()[0]
    help_text=run('-h')
    if 'wpa_supplicant' not in version or not re.search(r'^\s*nl80211\s*=',help_text,re.M):
        raise ValueError('nl80211-Treiber fehlt')
    for path in sorted(files.values()):
        print(f'{path.name} {path.stat().st_size} bytes')
    total=sum(len(gzip.compress(p.read_bytes(),mtime=0)) for p in files.values())
    print(version,'/ nl80211 OK / ARM64 QEMU OK')
    print(f'Geschätzte komprimierte Größe {total:,} Bytes')

if __name__=='__main__':
    root=Path(sys.argv[2])
    try:
        check(root,bundle(sys.argv[1],root))
    except subprocess.CalledProcessError as e:
        raise SystemExit(f'Client-Test fehlgeschlagen ({e.returncode}): {e.output}')
    except (OSError,ValueError,tarfile.TarError,subprocess.TimeoutExpired) as e:
        raise SystemExit(str(e))
