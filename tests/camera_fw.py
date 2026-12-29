#!/usr/bin/env python3
# Firmware stages 4-11 of boot/camera_probe2.c under QEMU: fake sysfs, real private
# mounts, ioctls answered by the PROBE_TEST stub. Says nothing about the real driver.
import pathlib,random,re,shutil,subprocess,tempfile
from concurrent.futures import ThreadPoolExecutor
import qr_frame as qr
qemu=shutil.which('qemu-aarch64-static')
assert qemu and shutil.which('bwrap'),'qemu-aarch64-static und bwrap erforderlich'
line=re.search(r'clang --target.*?-o build/camera-probe2\n',pathlib.Path('tools/probe-camera2.sh').read_text(),re.S).group()
line=line.replace('-o build/camera-probe2','-DPROBE_TEST -o build/camera-probe2-test')
lld=shutil.which('ld.lld') or subprocess.run("find $HOME/.rustup/toolchains /opt/intel -name ld.lld -print -quit 2>/dev/null",shell=True,text=True,capture_output=True).stdout.strip()
subprocess.run('mkdir -p build; '+line,shell=True,executable='/bin/bash',check=True,env={'lld':lld,'PATH':'/usr/bin:/bin'})
FILES=['fimc_is_fw2_imx260.bin','fimc_is_fw2_imx260_d.bin','fimc_is_fw2_2l1.bin','fimc_is_fw2_2l1_d.bin','setfile_4e6.bin','setfile_4e6_d.bin']
REAR=['setfile_2l1.bin','setfile_2l1_d.bin','companion_fw_2l1.bin','companion_fw_2l1_d.bin',*(f'companion_2l1_{k}_setfile{d}.bin' for k in ('master','mode') for d in ('','_d'))]
CHAIN={112:'30p',130:'i0s',132:'i0p',160:'m0s',170:'m0p'}
def run(*args,plan='',rear='109\n',path='',missing=None,node=True,lost=None,files={},end=True,lab=None,pre='exynos-fimc-is-pre0'):
    with tempfile.TemporaryDirectory(prefix='tp-camera-') as tmp:
        root=pathlib.Path(tmp); fake=root/'fake'; sysfs=fake/'sys'
        def put(name,text=''):
            p=sysfs/name; p.parent.mkdir(parents=True,exist_ok=True); p.write_text(text); return p
        put('bus/platform/devices/fimc-is_sensor_4e6@6A/driver')
        put('bus/platform/devices/fimc-is_sensor_2l1@5A/driver')
        put('class/video4linux/video101/name','exynos-fimc-is-ss0\n')
        if pre: put('class/video4linux/video109/name',pre+'\n')
        put('class/video4linux/video102/name','exynos-fimc-is-ss1\n')
        if node: put('class/video4linux/video110/name','exynos-fimc-is-30s\n')
        for n,name in CHAIN.items():
            if n!=lost: put(f'class/video4linux/video{n}/name',f'exynos-fimc-is-{name}\n')
        param=put('module/firmware_class/parameters/path',path+'\n'); wait=put('class/firmware/timeout','60\n')
        put('class/camera/rear/rear_sensorid',rear)
        folder=fake/'part/system/vendor/firmware'; folder.mkdir(parents=True)
        for f in FILES+REAR:
            if f!=missing: (folder/f).write_text('x')
        (fake/'plan').write_text(plan)
        for f,data in files.items(): (fake/f).write_bytes(data)
        for d in 'data','system': (root/d).mkdir()
        (root/'data/user').write_text('keep')
        put('class/block/sda14/uevent','MAJOR=8\nPARTN=14\nPARTNAME=%s\n'%('SYSTEM' if lab!='partition' else 'CACHE'))
        shutil.copy('build/lab-camera-test' if lab else 'build/camera-probe2-test',root/'probe'); shutil.copy(qemu,root/'qemu')
        r=subprocess.run(['bwrap','--unshare-user','--unshare-pid','--uid','0','--gid','0','--cap-add','ALL','--bind',tmp,'/',
            '--dev','/dev','--proc','/proc','/qemu','/probe',*args],text=not lab,capture_output=True,timeout=30)
        if lab:
            assert wait.read_text().startswith('60') and sorted(x.name for x in (root/'data').iterdir())==['user'],r
            return r.returncode,r.stdout
        assert not end or r.stdout.endswith('=== End ===\n'),(args,r)
        assert r.returncode in (0,1,2),(args,r)
        # Regular files keep old tails, sysfs does not; only the start counts here.
        assert param.read_bytes().split(b'\0')[0].startswith(path.encode()),param.read_bytes()
        changed='firmware path\n' in r.stdout
        if changed and not path: assert param.read_bytes()[:1]==b'\0'
        assert wait.read_text().startswith('60'),wait.read_text()
        assert sorted(x.name for x in (root/'data').iterdir())==['user'] and not list((root/'system').iterdir())
        assert len(list(folder.iterdir()))==len(FILES+REAR)-(missing is not None)
        opened=[n for n in CHAIN if f'open /dev/video{n}\n' in r.stdout]
        assert opened==([112,130] if args[0]=='7' else list(CHAIN) if args[0] in ('8','9','10','11') else [])[:len(opened)],r.stdout
        return r.returncode,r.stdout
code,out=run('4','front'); assert code==0 and 'result ok' in out and 'open /dev/video' not in out and 'rear_sensorid 109' in out,out
code,out=run('5'); assert code==0 and 'result ok' in out and 's_input 30s' not in out,out
order=['read rear_sensorid','open /dev/video102','s_input sensor','open /dev/video110','end_of_stream','close 30s','close ss','firmware-pfad zuruecksetzen','result ok']
assert [out.index(x) for x in order]==sorted(out.index(x) for x in order),out
code,out=run('6','front',path='/lib/x'); assert code==0 and 'firmware antwortet' in out,out
for plan,step in ('1','s_input sensor'),('2','end_of_stream'),('3','s_input 30s'):
    code,out=run('6',plan=plan)
    assert code==1 and f'{step} errno 22' in out and 'result fail' in out and 'close ss' in out and ('close 30s' in out)==(plan!='1'),out
for f in FILES:
    code,out=run('6',missing=f); assert code==1 and f'{f} errno 2' in out and 'rear_sensorid' not in out and 'open /dev/video' not in out,out
for rear in '0\n','','abc\n':
    code,out=run('6',rear=rear); assert code==1 and 'open /dev/video' not in out and 'zuruecksetzen' in out,out
for args in ('12',),('100',),('12','rear'):
    code,out=run(*args); assert code==2 and 'mount' not in out,out
code,out=run('5',node=False); assert code==2 and 'knoten 30s fehlt' in out,out
for stage,nodes,inputs in ('7',[112,130],['30s','i0s']),('8',list(CHAIN),['30s','i0s','m0s']):
    order=['open /dev/video102','s_input sensor','open /dev/video110',*(f'open /dev/video{n}' for n in nodes),'end_of_stream',
        *(f's_input {i}' for i in inputs),'firmware antwortet',*(f'close exynos-fimc-is-{CHAIN[n]}' for n in nodes[::-1]),
        'close 30s','close ss','firmware-pfad zuruecksetzen','result ok']
    code,out=run(stage); at=[out.index(x+'\n') for x in order]; assert code==0 and at==sorted(at),out
    for i,name in enumerate(inputs):
        code,out=run(stage,plan=str(3+i)); assert code==1 and f's_input {name} errno 22' in out and out.count('close ')==2+len(nodes),out
    code,out=run(stage,plan='2'); assert code==1 and 's_input 30s' not in out and 'close 30s' in out,out
    for n in nodes:
        code,out=run(stage,lost=n); assert code==2 and 'knoten passt nicht' in out and 'mount' not in out and 'open ' not in out,out
# Image memory, sensor mode, pictures. The stub refuses a wrong order of the calls.
def picture(text,mirror=False,dark=90,bright=120,slope=0,scale=14,W=1304,H=980,stride=1968):
    """As measured: 10 of 12 bits, black near 64, little contrast, noise of a few steps."""
    code=qr.render(qr.make_matrix(text),scale,4); left=(W-len(code[0]))//2; top=(H-len(code))//2
    rnd=random.Random(1); noise=[rnd.randint(-6,6) for _ in range(9973)]; out=bytearray(); k=0
    for y in range(H):
        row=[bright]*W
        if 0<=y-top<len(code): row[left:left+len(code[0])]=[bright if v else dark for v in code[y-top]]
        if mirror: row.reverse()
        row=[max(0,min(1023,v+slope*x//W+noise[(k+x)%9973])) for x,v in enumerate(row)]; k+=W
        line=bytearray()
        for a,b in zip(row[::2],row[1::2]): line+=(a|b<<12).to_bytes(3,'little')
        out+=line.ljust(stride,b'\0')
    return bytes(out)
def ordered(out,names):
    at=[out.index(x+'\n') for x in names]; assert at==sorted(at),out
    for x in names: assert out.splitlines().count(x)==1,(x,out)
CLOSE=[*(f'close exynos-fimc-is-{n}' for n in ('m0p','m0s','i0p','i0s','30p')),'close 30s','close ss','bildspeicher geloescht','firmware-pfad zuruecksetzen']
MEMORY=['firmware antwortet','s_fmt ss 1304 980 BG12','s_fmt 30s','s_fmt m0p','bildspeicher bereit','reqbufs 4 ss']
START=MEMORY+['reqbufs 4 30s','streamon 30s','streamon ss','sensor an']
STOP=['sensor aus','streamoff ss','streamoff 30s','reqbufs 0 ss','reqbufs 0 30s',*CLOSE]
code,out=run('9'); assert code==0 and 'streamon' not in out and out.splitlines().count('qbuf')==4,out; ordered(out,MEMORY+['reqbufs 0 ss',*CLOSE,'result ok'])
code,out=run('10'); assert code==0 and 'streamon ss' not in out and 'sensor an' not in out,out; ordered(out,MEMORY+['streamon 30s','streamoff 30s','reqbufs 0 ss','reqbufs 0 30s',*CLOSE,'result ok'])
for opts in {},{'mirror':True},{'dark':66,'bright':78},{'slope':200},{'dark':100,'bright':900},{'scale':7},{'scale':4}:
    code,out=run('11',files={'frame':picture(qr.WIFI,**opts)})
    assert code==0 and '\nqr test-code erkannt\nbilder gut ' in out and ' versatz 0\n' in out and re.search(r'\nqr ecken \d+ codes [1-9]',out),(opts,out)
    ordered(out,START+STOP+['result ok']); assert out.count('errno')==out.count('kmsg errno'),out
    assert qr.SSID not in out and qr.PASS not in out,out
code,out=run('11',files={'frame':picture('WIFI:T:WPA2;S:Fremdnetz;P:geheim-geheim;;')}); assert code==0 and 'anderer wlan-code' in out and 'Fremd' not in out and 'geheim' not in out,out
code,out=run('11',files={'frame':b'','silent':b''}); assert code==1 and out.count('\nkein bild')==10 and 'bilder gut 0' in out and 'result fail' in out,out; ordered(out,START+STOP)
code,out=run('11',files={'frame':b'','broken':b''}); assert code==1 and 'bilder gut 0 fehlerhaft 20' in out,out; ordered(out,START+STOP)
code,out=run('11',files={'frame':b'','hang':b''},end=False); assert code==2 and 'timeout\n' in out and 'bilder gut' not in out,out; ordered(out,START+['timeout']+STOP)
# The requests to the image processor: refused, never answered.
code,out=run('11',files={'frame':b'','shotbad':b''}); assert code==0 and 'kein qr-code erkannt' in out and 'abgelehnt 20' in out,out; ordered(out,START+STOP)
code,out=run('11',files={'frame':b'','shothang':b''}); assert code==0 and 'auftrag ohne antwort' in out and 'auftraege' not in out,out; ordered(out,START+['auftrag ohne antwort, sensor wird abgeschaltet']+STOP)
# Calls 1-5 are the chain. Every later one may fail, the way out must stay complete.
steps=['s_fmt ss 1304 980 BG12','s_fmt 30s','s_fmt m0p','reqbufs 4 ss','qbuf','qbuf','qbuf','qbuf','reqbufs 4 30s','streamon 30s','streamon ss','sensor an','dqbuf','auftrag','dqbuf','auftrag','antwort','qbuf']
with ThreadPoolExecutor(4) as pool: results=list(pool.map(lambda i: run('11',plan=str(6+i),files={'frame':b''}),range(len(steps))))
for i,name in enumerate(steps):
    code,out=results[i]
    assert code==(0 if i>12 else 1) and f'{name} errno 22' in out,(i,out); ordered(out,[x for x in CLOSE if i>2 or x!='bildspeicher geloescht'])
    for need,since in ('reqbufs 0 ss',3),('reqbufs 0 30s',8),('streamoff 30s',9),('streamoff ss',10),('sensor aus',11):
        assert (need+'\n' in out)==(i>=since),(i,need,out)
# The rear camera: its companion chip comes before everything else, or the driver
# stops the kernel, and goes first on the way out, or the sensor does not sleep.
REARPIC=dict(W=2016,H=1512,stride=3024)
def back(*args,rear='29\n',**opts): return run(*args,'rear',rear=rear,**opts)
swap=lambda names:[x.replace('1304 980','2016 1512') for x in names]
RCLOSE=['close pre',*CLOSE]; RSTOP=[*STOP[:5],*RCLOSE]
code,out=back('4'); assert code==0 and 'open /dev/video101' not in out and 'open /dev/video110' not in out,out
ordered(out,['mkdir vendor/camera','read rear_sensorid','open /dev/video109','s_input pre','close pre','result ok'])
code,out=back('8'); assert code==0,out
ordered(out,['s_input pre','open /dev/video101','s_input sensor','open /dev/video110','end_of_stream','s_input 30s','s_input m0s',*[x for x in RCLOSE if x!='bildspeicher geloescht'],'result ok'])
for f in REAR:
    code,out=back('6',missing=f); assert code==1 and f'{f} errno 2' in out and 'open /dev/video' not in out,out
code,out=back('8',rear='109\n'); assert code==1 and 'open /dev/video' not in out,out
for pre in None,'exynos-fimc-is-ss9':
    code,out=back('8',pre=pre); assert code==2 and 'mount' not in out,out
code,out=back('11',plan='1'); assert code==1 and 's_input pre errno 22' in out and 'close pre' in out and 'open /dev/video101' not in out and 'open /dev/video110' not in out,out
code,out=back('10'); assert code==0,out; ordered(out,swap(MEMORY)+['streamon 30s','streamoff 30s','reqbufs 0 ss','reqbufs 0 30s',*RCLOSE,'result ok'])
for opts in {},{'dark':66,'bright':78},{'slope':200},{'scale':22},{'scale':8},{'scale':5}:
    code,out=back('11',files={'frame':picture(qr.WIFI,**REARPIC,**opts)})
    assert code==0 and '\nqr test-code erkannt\n' in out and re.search(r' fokus \d+ versatz 0\n',out),(opts,out)
    ordered(out,swap(START)+RSTOP+['result ok']); assert qr.SSID not in out and qr.PASS not in out,out
code,out=back('11',files={'frame':b'','hang':b''},end=False); assert code==2; ordered(out,swap(START)+['timeout']+RSTOP)
code,out=back('11',files={'frame':b'','shothang':b''}); assert code==0; ordered(out,swap(START)+['auftrag ohne antwort, sensor wird abgeschaltet']+RSTOP)
with ThreadPoolExecutor(4) as pool: results=list(pool.map(lambda i: back('11',plan=str(2+i),files={'frame':b''}),range(23)))
for i,(code,out) in enumerate(results):
    assert out.count('close pre\n')==out.count('close ss\n')==1 and code==(0 if i>17 else 1),(i,out)
    for need,since in ('reqbufs 0 ss',8),('reqbufs 0 30s',13),('streamoff 30s',14),('streamoff ss',15),('sensor aus',16): assert (need+'\n' in out)==(i>=since),(i,need,out)
# The same chain as /sbin/lab-camera: records for the service instead of a report.
subprocess.run(['bash','boot/build-camera.sh','build/lab-camera-test','-DPROBE_TEST'],check=True)
def records(data):
    out=[]
    while data:
        n={'V':19200,'Q':97,'N':32,'E':32}[chr(data[0])]; assert len(data)>n,(data[:1],len(data)); out.append((chr(data[0]),data[1:1+n])); data=data[1+n:]
    return out
def said(got): return [(k,v.rstrip(b'\0').decode()) for k,v in got if k in 'NE']
code,out=run('front',lab='ok',files={'frame':picture(qr.WIFI)}); got=records(out)
assert code==0 and got[0][0]=='V' and got[-1]==('Q',qr.SSID.encode().ljust(33,b'\0')+qr.PASS.encode().ljust(64,b'\0')) and not said(got),(code,said(got))
# Upright and mirrored: a dark top left corner of the sensor lands at the bottom right.
corner=bytearray(picture(qr.WIFI)); dark=(64|64<<12).to_bytes(3,'little')
for y in range(200): corner[y*1968:y*1968+300]=dark*100
code,out=run('front',lab='ok',files={'frame':bytes(corner)}); v=records(out)[0][1]
assert v[-1]<20 and v[0]>150 and v[119]>150 and v[-120]>150,(v[-1],v[0],v[119],v[-120])
code,out=run('front',lab='ok',files={'frame':picture('https://example.org')}); assert code==0 and said(records(out))==[('N','NOT A WI-FI CODE'),('E','NO WI-FI CODE FOUND')],said(records(out))
for want,opts in {'SYSTEM PARTITION ERRNO 19':{'lab':'partition'},'NO FRONT CAMERA':{'lost':170},'S INPUT 30S ERRNO 22':{'plan':'3'},'STREAMON SS ERRNO 22':{'plan':'16'},
                  'FIMC IS FW2 2L1.BIN ERRNO 2':{'missing':'fimc_is_fw2_2l1.bin'},'NO PICTURE':{'files':{'frame':b'','silent':b''}}}.items():
    code,out=run('front',**{'lab':'ok','files':{'frame':b''},**opts}); assert said(records(out))==[('E',want)],(want,said(records(out)))
code,out=run('front',lab='ok',files={'frame':b'','term':b''}); got=records(out); assert code==0 and got and not said(got) and all(k=='V' for k,_ in got),(code,said(got))
# With the rear camera, which is the default, and what "front" on the command line selects.
rearpic=picture(qr.WIFI,**REARPIC)
code,out=run(lab='ok',rear='29\n',files={'frame':rearpic}); got=records(out)
assert code==0 and got[0][0]=='V' and got[-1][0]=='Q' and not said(got),(code,said(got))
# Upright and not mirrored: the top left corner of the sensor lands at the top right.
corner=bytearray(rearpic)
for y in range(400): corner[y*3024:y*3024+600]=dark*200
code,out=run(lab='ok',rear='29\n',files={'frame':bytes(corner)}); v=records(out)[0][1]
assert v[119]<20 and v[0]>150 and v[-1]>150 and v[-120]>150,(v[119],v[0],v[-1],v[-120])
for want,opts in {'NO REAR CAMERA':{'pre':None},'S INPUT PRE ERRNO 22':{'plan':'1'}}.items():
    code,out=run(lab='ok',rear='29\n',files={'frame':b''},**opts); assert said(records(out))==[('E',want)],(want,said(records(out)))
assert b'/fake' not in pathlib.Path('build/lab-camera').read_bytes()
binary=pathlib.Path('build/camera-probe2-test').read_bytes(); assert b'/fake' in binary
print('Camera firmware stages PASS')
