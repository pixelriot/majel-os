"""Build a RAM-only boot experiment from a verified hero2lte backup."""
from pathlib import Path
import hashlib, gzip, struct, subprocess as sp, sys, shutil, zlib, lzma

root = Path(__file__).resolve().parents[1]
src = Path(sys.argv[1]).resolve()
lab_app = sys.argv[2:]==['--lab-app']
lab = lab_app or sys.argv[2:]==['--lab']
screen = sys.argv[2:]==['--screen']
https = sys.argv[2:]==['--https']
internet = https or sys.argv[2:]==['--internet']
wpa = internet or screen or sys.argv[2:]==['--wpa']
wifi = wpa or sys.argv[2:]==['--wifi']
if sys.argv[2:] and not (wifi or lab):
    raise SystemExit('Expected backup directory and optional --wifi, --wpa, --screen, --internet --https, --lab or --lab-app')
init_name='init-lab' if lab else 'init-https' if https else 'init-internet' if internet else 'init-screen' if screen else 'init-wpa' if wpa else 'init-wifi' if wifi else 'init'
out = root/'build'
out.mkdir(exist_ok=True)
sp.run(['sha256sum','-c','SHA256SUMS'],cwd=src,check=True)
def require(ok):
    if not ok:
        raise ValueError('Unexpected hero2lte image layout or checksum')

def unpack(b):
    require(b[:8]==b'ANDROID!')
    k,_,r,_,second,_,_,page,d,_=struct.unpack_from('<10I',b,8)
    require(page==2048 and not second)
    pos=page
    parts=[]
    h=hashlib.sha1()
    for size in (k,r,0,d):
        data=b[pos:pos+size]
        require(len(data)==size)
        h.update(data+struct.pack('<I',size))
        parts.append(data)
        pos+=(size+page-1)//page*page
    require(h.digest()==b[576:596] and parts[3][:4]==b'DTBH')
    require(b[pos:pos+16]==b'SEANDROIDENFORCE')
    return parts

boot=(src/'BOOT.img').read_bytes()
kernel,ram,_,dt=unpack(boot)
require(unpack((src/'RECOVERY.img').read_bytes())[::3]==[kernel,dt])
cfg=zlib.decompress(kernel[kernel.index(b'IKCFG_ST')+8:],31)
require(all(x+b'=y\n' in cfg for x in [b'CONFIG_RD_GZIP',b'CONFIG_DEVTMPFS',b'CONFIG_FB']))
(out/'kernel.config').write_bytes(cfg)
(out/'Image').write_bytes(kernel)
(out/'dt.img').write_bytes(dt)
(out/'original.cpio').write_bytes(lzma.decompress(ram))
lld=shutil.which('ld.lld') or next(Path.home().glob('.rustup/toolchains/stable-*/lib/rustlib/*/bin/gcc-ld/ld.lld'),None) or next(Path('/opt/intel').glob('oneapi/compiler/*/bin/compiler/ld.lld'))
sp.run(['clang','--target=aarch64-linux-gnu','-Os','-Wall','-Werror','-ffreestanding','-fno-stack-protector','-static','-nostdlib','-fuse-ld='+str(lld),'-DGALAXY_MIC',*(['-DGALAXY_WIFI'] if wifi else []),*(['-DGALAXY_JOIN'] if wpa else []),*(['-DGALAXY_SCREEN'] if screen else []),*(['-DGALAXY_INTERNET'] if internet else []),*(['-DGALAXY_HTTPS'] if https else []),*(['-DGALAXY_LAB'] if lab else []),root/'boot/init.c','-o',out/init_name],check=True)
for name in ('probe', 'preview', 'grab'):
    sp.run(['clang','--target=aarch64-linux-gnu','-Os','-ffunction-sections','-Wl,--gc-sections','-Wall','-Werror','-ffreestanding','-fno-stack-protector','-static','-nostdlib','-fuse-ld='+str(lld),root/'boot'/f'{name}.c','-o',out/name],check=True)
sp.run(['qemu-aarch64-static',out/init_name],check=True,timeout=5)
archive=bytearray()
def pad(buf,n):
    buf.extend(bytes(-len(buf)%n))
def entry(name,ino,mode,data=b'',major=0,minor=0):
    fields=[ino,mode,0,0,1,0,len(data),0,0,major,minor,len(name)+1,0]
    archive.extend(('070701'+''.join('%08x'%i for i in fields)+name+'\0').encode())
    pad(archive,4)
    archive.extend(data)
    pad(archive,4)
entry('proc',5,0o40755)
entry('sys',4,0o40755)
entry('dev',1,0o40755)
entry('dev/console',2,0o20600,major=5,minor=1)
entry('init',3,0o100755,(out/init_name).read_bytes())
if wifi or lab:
    names=('bcmdhd_sta.bin_c0_plus_blob','bcmdhd_clm.blob','nvram.txt_c0_plus','nvram.txt_murata_c0_plus')
    files={name:(src/'wifi'/name).read_bytes() for name in names}
    require((src/'wifi/SHA256SUMS').read_text()==''.join(
        f'{hashlib.sha256(data).hexdigest()}  {name}\n' for name,data in files.items()))
    for i,path in enumerate(('vendor','vendor/etc','vendor/etc/wifi'),10):
        entry(path,i,0o40755)
    for i,(name,data) in enumerate(files.items(),20):
        entry('vendor/etc/wifi/'+name,i,0o100400,data)
if lab:
    if lab_app:
        engine=(out/'m18/engine').read_bytes()
        require(hashlib.sha256(engine).hexdigest()=='8ebe2756cc8083bf6301bb68735c683c6c8cf953e494bf630f50469dd0d03c12')
        entry('app',67,0o40711)
        entry('app/engine',68,0o100555,engine)
    sp.run(['bash','wifi/build-screen.sh','--lab-app' if lab_app else '--lab'],cwd=root,check=True)
    sp.run(['bash','boot/build-camera.sh'],cwd=root,check=True)
    sp.run(['clang','--target=aarch64-linux-gnu','-Os','-Wall','-Werror','-ffreestanding',
            '-fno-stack-protector','-static','-nostdlib','-fuse-ld='+str(lld),
            root/'boot/lab_net.c','-o',out/'lab-net'],check=True)
if wpa or lab:
    dhcp=(out/'dhcp/busybox').read_bytes()
    require((out/'dhcp/SHA256SUMS').read_text()==hashlib.sha256(dhcp).hexdigest()+'  busybox\n')
    entry('run',50,0o40755 if lab else 0o40700)
    entry('bin',51,0o40755)
    entry('bin/busybox',52,0o100755,dhcp)
    bundle=out/'wpa'
    names=('lib/libc.musl-aarch64.so.1','lib/libcrypto.so.3','lib/libdbus-1.so.3',
           'lib/libnl-3.so.200','lib/libnl-genl-3.so.200','lib/libpcsclite.so.1',
           'lib/libssl.so.3','sbin/wpa_supplicant')
    libs={name:(bundle/name).read_bytes() for name in names}
    require((bundle/'SHA256SUMS').read_text()==''.join(
        f'{hashlib.sha256(data).hexdigest()}  {name}\n' for name,data in libs.items()))
    entry('lib',30,0o40755)
    entry('sbin',31,0o40755)
    if lab:
        service=(out/('lab-app' if lab_app else 'lab')).read_bytes()
        if lab_app:
            require(b'build_program' in service and b'1 DECISION' in service)
        entry('sbin/lab',59,0o100755,service)
        for ino,name in enumerate(('libjson-c.so.5','libhttp_parser.so.2.9'),61):
            entry('lib/'+name,ino,0o100755,(out/'api/usr/lib'/name).read_bytes())
        entry('sbin/lab-net',60,0o100755,(out/'lab-net').read_bytes())
        # Mount points of the camera process, empty for everyone else.
        entry('system',64,0o40755)
        entry('data',65,0o40755)
        entry('sbin/lab-camera',66,0o100755,(out/'lab-camera').read_bytes())
    entry('sbin/lease',53,0o100755,(root/'wifi'/('internet-lease.sh' if internet or lab else 'lease.sh')).read_bytes())
    entry('lib/ld-musl-aarch64.so.1',32,0o120777,b'libc.musl-aarch64.so.1')
    for i,(name,data) in enumerate(libs.items(),40):
        entry(name,i,0o100755,data)
if internet or lab:
    sp.run(['bash','wifi/build-screen.sh','--api-app' if lab_app else '--api' if lab else '--https' if https else '--internet'],cwd=root,check=True)
    entry('etc',55,0o40755)
    client=(out/('api-app-client' if lab_app else 'api-client' if lab else 'https' if https else 'internet')).read_bytes()
    if lab_app:
        require(all(marker in client for marker in (b'majel_program', b'APP1 ', b'build_program', b'Names and games:')))
    entry('sbin/internet',56,0o100755,client)
    if https or lab:
        import re
        pem=Path('/etc/ssl/cert.pem').read_bytes()
        certs=re.findall(rb'-----BEGIN CERTIFICATE-----[a-zA-Z0-9+/=\r\n]+-----END CERTIFICATE-----',pem)
        require(len(certs)>0 and len(certs)==pem.count(b'-----BEGIN CERTIFICATE-----'))
        entry('etc/ssl',57,0o40755)
        entry('etc/ssl/cert.pem',58,0o100444,b'\n'.join(certs)+b'\n')
if screen:
    sp.run(['bash','wifi/build-screen.sh'],cwd=root,check=True)
    entry('sbin/screen',54,0o100755,(out/'screen').read_bytes())
entry('TRAILER!!!',0,0)
pad(archive,512)
sp.run(['cpio','-itv'],input=archive,check=True)
new=gzip.compress(bytes(archive),mtime=0)
image=bytearray(boot[:2048])
struct.pack_into('<I',image,16,len(new))
h=hashlib.sha1()
for chunk in (kernel,new,b'',dt):
    h.update(chunk+struct.pack('<I',len(chunk)))
    image.extend(chunk)
    pad(image,2048)
image[576:596]=h.digest()
image.extend(b'SEANDROIDENFORCE')
require(len(image)<=len(boot) and unpack(image)==[kernel,new,b'',dt])
require(gzip.decompress(unpack(image)[1])==archive)
target=out/('hero2lte-lab-m20.img' if lab_app else 'hero2lte-lab.img' if lab else 'hero2lte-https.img' if https else 'hero2lte-internet.img' if internet else 'hero2lte-screen.img' if screen else 'hero2lte-wpa.img' if wpa else 'hero2lte-wifi.img' if wifi else 'hero2lte-ram.img')
target.write_bytes(image)
print(target,len(image),hashlib.sha256(image).hexdigest())
