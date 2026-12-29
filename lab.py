#!/usr/bin/env python3
"""Control the installed Galaxy development service over the local USB cable."""
import argparse,fcntl,os,re,select,shutil,struct,subprocess,sys,time,tty
from pathlib import Path
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
ROOT=Path(__file__).resolve().parent
sys.path.insert(1,str(ROOT/'host'))
import usb_link
from signing import package

KEY=ROOT/'backups/hero2lte-iZcfSWAS/lab.key'
LIMIT=1024*1024

def signing_key():
    if KEY.stat().st_mode & 0o077:
        raise RuntimeError('lab.key muss privat sein (chmod 600).')
    return Ed25519PrivateKey.from_private_bytes(KEY.read_bytes())

def build(source):
    source=Path(source)
    if source.suffix=='.c':
        target=ROOT/'build/lab-program'
        lld=shutil.which('ld.lld') or next(Path.home().glob('.rustup/toolchains/stable-*/lib/rustlib/*/bin/gcc-ld/ld.lld'))
        subprocess.run(['clang','--target=aarch64-linux-gnu','-Os','-Wall','-Werror',
                        '-ffreestanding','-fno-stack-protector','-static','-nostdlib',
                        '-fuse-ld='+str(lld),source.resolve(),'-o',target],check=True)
        source=target
    data=source.read_bytes()
    if not (64<=len(data)<=LIMIT and data.startswith(b'\x7fELF\x02\x01') and data[18:20]==b'\xb7\x00'):
        raise RuntimeError('ARM64-ELF bis 1 MiB erforderlich.')
    return data

def connect(timeout):
    end=time.monotonic()+timeout
    warned=None
    while True:
        matches=[]
        for path in usb_link.USB.iterdir():
            port=path.resolve()
            if port!=path and (node:=usb_link.candidate(port)):
                matches.append((port,node))
        if len(matches)>1:raise RuntimeError('Mehrere passende USB-Geräte.')
        if matches:
            port,node=matches[0]
            path=Path('/dev')/node.name
            try:
                fd=os.open(path,os.O_NOCTTY|os.O_NONBLOCK|os.O_RDWR)
            except PermissionError:
                if warned!=path:
                    print(f'Bei Bedarf in einem zweiten Terminal: sudo setfacl -m u:{os.getuid()}:rw {path}',flush=True)
                    warned=path
            except FileNotFoundError:
                pass
            else:
                try:
                    device=os.fstat(fd).st_rdev
                    if (node/'dev').read_text().strip()!=f'{os.major(device)}:{os.minor(device)}' or usb_link.candidate(port)!=node:
                        raise RuntimeError('USB-Gerät hat gewechselt.')
                    fcntl.flock(fd,fcntl.LOCK_EX|fcntl.LOCK_NB)
                    tty.setraw(fd)
                    # End a live picture whose viewer was killed, and drop what it left.
                    usb_link.transmit(fd,b'.')
                    end=time.monotonic()+5
                    quiet=.1
                    while time.monotonic()<end and select.select([fd],[],[],quiet)[0] and os.read(fd,65536):quiet=.5
                    return fd
                except BaseException:
                    os.close(fd)
                    raise
        if time.monotonic()>=end:raise TimeoutError('Galaxy-USB nicht verfügbar.')
        time.sleep(.25)

def receive(fd,deadline):
    buf=b''
    while time.monotonic()<deadline:
        if not select.select([fd],[],[],.2)[0]:continue
        chunk=os.read(fd,4096)
        if not chunk:raise RuntimeError('USB getrennt.')
        buf+=chunk
        while b'\n' in buf:
            row,buf=buf.split(b'\n',1)
            yield row.rstrip(b'\r')
        if len(buf)>512:raise RuntimeError('Ungültige USB-Antwort.')
    raise TimeoutError('Keine Bestätigung vom Galaxy.')

def challenge(fd,network=False,ai=False,profile=False,optional=False,standalone=False):
    hello=lambda row:re.fullmatch(rb'TP-LAB ([12345]) (READY|RUNNING|LIVE) ([0-9a-f]{64})',row)
    for asked in range(5):
        usb_link.transmit(fd,b'?')
        try:
            rows=receive(fd,time.monotonic()+4.0)
            for row in rows:
                match=hello(row)
                if match:
                    # A busy device answers every question it missed, only the
                    # last nonce is valid.
                    try:
                        late=asked
                        while late:
                            newer=hello(next(rows))
                            if newer:match=newer;late-=1
                    except TimeoutError:pass
                    if standalone and match[1]!=b'5':
                        raise RuntimeError('MAJEL OS 2.5 erforderlich.')
                    if profile and match[1] not in (b'4',b'5'):
                        if optional:return None
                        raise RuntimeError('WLAN-Profile benötigen MAJEL OS 2.3.')
                    if ai and match[1] not in (b'3',b'4',b'5'):
                        raise RuntimeError('Direkte KI benötigt das neue Lab-Image.')
                    if network and match[1]==b'1':
                        raise RuntimeError('Das installierte Lab-Image unterstützt noch kein WLAN.')
                    return match[2].decode(),bytes.fromhex(match[3].decode())
        except TimeoutError:
            pass
    raise TimeoutError('Entwicklungsmodus antwortet nicht.')

PROFILE={'wifi-status':b'W','wifi-setup':b'P','wifi-forget':b'F','wifi-off':b'O','wifi-connect':b'J'}

ASSISTANT={'ai-setup':b'K','ai-status':b'A','ai-forget':b'E','clock':b'T'}

def assistant(fd,mode,data=b'',key=None):
    _,nonce=challenge(fd,standalone=True)
    usb_link.transmit(fd,package(key or signing_key(),nonce,ASSISTANT[mode],data))
    for line in receive(fd,time.monotonic()+15):
        if mode=='clock' and re.fullmatch(rb'LAB CLOCK [RS] [0-9]{10}',line):
            return line[10:].decode()
        if re.fullmatch(rb'LAB AI (PENDING|READY|EMPTY|LOCKED)',line):
            return line[7:].decode()
        if line==b'LAB AI EXISTS':
            raise RuntimeError('KI-Profil vorhanden. Entfernen mit ./lab.py ai-forget')
        if line==b'LAB AI PROFILE':
            raise RuntimeError('Zuerst ./lab.py wifi-setup ausführen.')
        if line==b'LAB CLOCK ERROR':
            raise RuntimeError('Keine brauchbare Geräteuhr für TLS verfügbar.')
        if line in (b'LAB ERROR',b'LAB DENIED',b'LAB BUSY'):raise RuntimeError(line.decode())

# Seit 2.32 ohne PIN: feste, öffentliche Kennung wie OPEN_PIN in boot/lab_assistant.h.
# Wer das Galaxy hat, kann WLAN-Passwort, API-Key und Logbuch lesen.
OPEN_PIN='0000'

def seal_assistant(secret,pin,clock):
    from cryptography.hazmat.primitives.kdf.scrypt import Scrypt
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    if not re.fullmatch(r'sk-[a-zA-Z0-9_-]{9,509}',secret):
        raise RuntimeError('Ungültiger API-Key.')
    if not re.fullmatch('[0-9]{4}',pin):raise RuntimeError('PIN benötigt genau 4 Ziffern.')
    if not re.fullmatch(r'[RS] [0-9]{10}',clock):raise RuntimeError('Geräteuhr ungültig.')
    header=(clock.replace(' ','')+str(int(time.time()))).encode()
    magic=b'MAJELAI\0'
    salt,iv=os.urandom(16),os.urandom(12)
    secret_key=Scrypt(salt=salt,length=32,n=32768,r=8,p=1).derive(pin.encode())
    body=header+secret.encode().ljust(513,b'\0')
    return magic+salt+iv+AESGCM(secret_key).encrypt(iv,body,magic)

def setup_assistant(fd):
    import getpass,resource,warnings
    if assistant(fd,'ai-status')!='EMPTY':
        raise RuntimeError('KI-Profil vorhanden oder Einrichtung aktiv. Status mit ./lab.py ai-status prüfen.')
    if profile(fd)=='EMPTY':raise RuntimeError('Zuerst ./lab.py wifi-setup ausführen.')
    if not sys.stdin.isatty():raise RuntimeError('Bitte im interaktiven Terminal starten.')
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    print('Der Schlüssel liegt ohne PIN-Schutz auf dem Galaxy. Wer das Gerät hat, kann ihn auslesen.')
    print('Separaten Test-Key mit niedrigem Ausgabenlimit verwenden.')
    print('Jeder Tipp auf ASK COMPUTER sendet eine kostenpflichtige Anfrage an OpenAI.')
    with warnings.catch_warnings():
        warnings.simplefilter('error',getpass.GetPassWarning)
        try:
            secret=getpass.getpass('Neuer OpenAI Test-Key (verdeckt) ').strip()
        except (EOFError,getpass.GetPassWarning) as exc:
            raise RuntimeError('Keine sichere Eingabe möglich.') from exc
    payload=seal_assistant(secret,OPEN_PIN,assistant(fd,'clock'))
    if assistant(fd,'ai-setup',payload)!='PENDING':raise RuntimeError('Einrichtung fehlgeschlagen.')
    print('Das Galaxy speichert den Schlüssel und verbindet sich. Fragt es noch nach der alten PIN, innerhalb von 3 Minuten eingeben.')
    print('Sobald ASK COMPUTER erscheint, USB abziehen und die Schaltfläche antippen.')

def seal(credentials,pin):
    from cryptography.hazmat.primitives.kdf.scrypt import Scrypt
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    if not re.fullmatch('[0-9]{4}',pin):raise RuntimeError('PIN benötigt genau 4 Ziffern.')
    salt,iv=os.urandom(16),os.urandom(12)
    secret=Scrypt(salt=salt,length=32,n=32768,r=8,p=1).derive(pin.encode())
    magic=b'MAJEL02\0'
    body=b'AUTO '+credentials[6:-1]
    return magic+salt+iv+AESGCM(secret).encrypt(iv,body.ljust(135,b'\0'),magic)

def setup_profile():
    import wifi_join
    credentials=wifi_join.prompt()
    try:return seal(credentials,OPEN_PIN)
    finally:wifi_join.wipe(credentials)

def profile(fd,mode='wifi-status',data=b'',key=None,optional=False):
    result=challenge(fd,profile=True,optional=optional)
    if result is None:return 'EMPTY'
    usb_link.transmit(fd,package(key or signing_key(),result[1],PROFILE[mode],data))
    for line in receive(fd,time.monotonic()+15):
        if re.fullmatch(rb'LAB WIFI (CONNECTING|LOCKED|SAVED|ONLINE|EMPTY)',line):
            return line.split()[-1].decode()
        if line==b'LAB PROFILE ERROR':
            raise RuntimeError('Profil oder Speicher prüfen. wifi-setup überschreibt kein vorhandenes Profil.')
        if line in (b'LAB DENIED',b'LAB BUSY',b'LAB ERROR'):raise RuntimeError(line.decode())

def network(fd,mode,credentials=None,key=None,api_key=None,question=None):
    import wifi_join
    ai=mode=="ai"
    _,nonce=challenge(fd,network=True,ai=ai)
    required={b'WIFI START',b'WIFI IFF_UP 1',b'WIFI IFF_DOWN 1'}
    scan=mode=='scan'
    reuse=credentials is None and mode in ('https','ai')
    if reuse:
        body=f'LIVE {int(time.time())}'.encode()
        required={b'WIFI REUSED',b'WIFI GATEWAY OK',b'WIFI DNS OK',b'WIFI TCP443 OK',b'WIFI TLS VERIFIED',b'WIFI HTTP 401'}
    elif scan:
        body=b'SCAN'
        required.add(b'WIFI SCAN START 0')
    else:
        if mode not in ('https','ai') or not credentials or not credentials.startswith(b'\nJOIN '):
            raise RuntimeError('WLAN-Zugangsdaten fehlen.')
        body=f'HTPS {int(time.time())} '.encode()+credentials[6:-1]
        required.update((b'WIFI WPA2 OK',b'WIFI IPV4 OK',b'WIFI GATEWAY OK',b'WIFI DNS OK',
                         b'WIFI TCP443 OK',b'WIFI TLS VERIFIED',b'WIFI HTTP 401'))
    if ai:
        if not api_key or not re.fullmatch(r'sk-[a-zA-Z0-9_-]{9,509}',api_key):
            raise RuntimeError('Ungültiger API-Key.')
        if not question or len(question.encode())>512 or not question.isprintable():
            raise RuntimeError('Bitte eine Frage mit maximal 512 UTF-8-Bytes eingeben.')
        body=(b'ASK2 ' if reuse else b'ASK1 ')+body[5:]+b'\n'+api_key.encode()+b'\n'+question.encode()
        required.remove(b'WIFI HTTP 401')
        required.update((b'WIFI HTTP 200',b'LAB ANSWER'))
    usb_link.transmit(fd,package(key or signing_key(),nonce,b'N',body))
    del body
    cells=False
    for line in receive(fd,time.monotonic()+(30 if scan else 110 if ai else 95)):
        if ai and line==b'LAB ANSWER':
            required.discard(line)
            print('Antwort auf dem Galaxy angezeigt.',flush=True)
            continue
        if line==b'LAB NET OK':
            if required or (scan and not cells):
                raise RuntimeError('Unvollständige WLAN-Bestätigung.')
            return 'WIFI PASS'
        if line in (b'LAB OFFLINE',b'LAB NET FAIL',b'LAB DENIED',b'LAB BUSY',b'LAB ERROR',b'LAB SIZE'):
            raise RuntimeError(line.decode())
        if re.fullmatch(rb'WIFI CELLS [0-9]{1,5}',line):
            cells=True
        elif not (wifi_join.ALLOWED.fullmatch(line) or re.fullmatch(
                rb'WIFI SCAN (?:(?:START|READ) -?[0-9]{1,10}|INVALID|TIMEOUT)',line)):
            continue
        required.discard(line)
        print(line.decode(),flush=True)

def camera(fd,mode,key=None):
    """Open or leave the scan page, or read the camera's own log lines. No pictures, no codes."""
    start=0
    while True:
        _,nonce=challenge(fd)
        data={'camera-scan':b'S','camera-end':b'E'}.get(mode,b'L%d'%start)
        usb_link.transmit(fd,package(key or signing_key(),nonce,b'C',data))
        for line in receive(fd,time.monotonic()+15):
            row=re.fullmatch(rb'LAB CAMLOG ([0-9]+) ([0-9]+) (.*)',line)
            if row:
                start=int(row[1])+1
                print(f'{int(row[2])/1000:10.3f} {row[3].decode("ascii","replace")}')
            elif line==b'LAB CAMLOG MORE':break
            elif line in (b'LAB CAMLOG END',b'LAB CAMERA ON',b'LAB CAMERA OFF'):return line[4:].decode()
            elif line in (b'LAB ERROR',b'LAB DENIED',b'LAB BUSY'):raise RuntimeError(line.decode())

def screen(fd,mode,key=None):
    """The power key over USB: display on, off or only its state."""
    _,nonce=challenge(fd)
    usb_link.transmit(fd,package(key or signing_key(),nonce,b'B',{'screen-on':b'1','screen-off':b'0'}.get(mode,b'?')))
    for line in receive(fd,time.monotonic()+5):
        if line in (b'LAB SCREEN ON',b'LAB SCREEN OFF'):return line[4:].decode()
        if line in (b'LAB ERROR',b'LAB DENIED',b'LAB BUSY'):raise RuntimeError(line.decode())

def screenshot(fd,key=None,directory=None):
    """One picture of the display as it is now, without loss. Can show the network name or answers."""
    import screenshot as shot
    from datetime import datetime
    width,height=shot.WIDTH,shot.HEIGHT
    key=key or signing_key()
    pixels=bytearray();row=b'';ask=b'S'
    while ask:
        _,nonce=challenge(fd)
        usb_link.transmit(fd,package(key,nonce,b'V',ask))
        for line in receive(fd,time.monotonic()+10):
            if line.startswith(b'LAB SHOT D '):
                data=line[11:]
                if not data or len(data)>384 or len(data)%12:raise RuntimeError('Fehlerhafter Bildblock.')
                for i in range(0,len(data),12):
                    row+=bytes.fromhex(data[i+6:i+12].decode())*int(data[i:i+6],16)
                    if len(row)>width*3:raise RuntimeError('Ungültige Bildzeile.')
                if len(row)==width*3:pixels+=row;last,row=row,b''
            elif match:=re.fullmatch(rb'LAB SHOT R ([0-9]{1,4})',line):
                if row or not pixels:raise RuntimeError('Ungültige Bildzeile.')
                pixels+=last*int(match[1])
            elif match:=re.fullmatch(rb'LAB SHOT NEXT ([0-9]{1,4})',line):
                if row or len(pixels)!=int(match[1])*width*3:raise RuntimeError('Bildzeilen fehlen.')
                ask=b'R'+match[1];break
            elif line==b'LAB SHOT %d %d'%(width,height):ask=b'R0';break
            elif line==b'LAB SHOT END':ask=None;break
            elif line in (b'LAB ERROR',b'LAB DENIED',b'LAB BUSY'):raise RuntimeError(line.decode())
            if len(pixels)>width*height*3:raise RuntimeError('Ungültige Bildgröße.')
    data=shot.png(bytes(pixels))
    directory=Path(directory or ROOT/'private/screenshots')
    directory.mkdir(mode=0o700,parents=True,exist_ok=True)
    path=directory/datetime.now().strftime('majel-%Y%m%d-%H%M%S-%f.png')
    with os.fdopen(os.open(path,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600),'wb') as out:out.write(data)
    return path

def storage(fd,create=False,key=None):
    _,nonce=challenge(fd)
    usb_link.transmit(fd,package(key or signing_key(),nonce,b'I' if create else b'D'))
    for line in receive(fd,time.monotonic()+25):
        match=re.fullmatch(rb'LAB STORAGE OK ([0-9a-f]{32}) ([0-9]+)',line)
        if match:
            return match[1].decode(),int(match[2])
        if re.fullmatch(rb'LAB STORAGE ERROR [A-Z]+|LAB DENIED|LAB ERROR',line):
            raise RuntimeError(line.decode())

# M09: local speech files. Pinned in stt/manifest.h, i.e. in the boot image.
STT_FILES=((b'E',ROOT/'build/stt/majel-stt','STT_ENGINE'),(b'M',ROOT/'build/stt/ggml-base-q5_1.bin','STT_MODEL'))
STT_CHUNK=1000000
# M11: second local engine, chosen on the Galaxy. Pinned in stt/manifest_parakeet.h.
STT_FILES_B=((b'B',ROOT/'build/stt/parakeet/majel-parakeet','STT_B_ENGINE'),
             (b'N',ROOT/'build/stt/parakeet/parakeet-tdt-0.6b-v3-Q4_K_M.gguf','STT_B_MODEL'))
# Third local engine: tinyasr. Pinned in stt/manifest_tinyasr.h.
STT_FILES_C=((b'C',ROOT/'build/stt/tinyasr/majel-tinyasr','STT_C_ENGINE'),
             (b'O',ROOT/'build/stt/tinyasr/fr-de.tzf','STT_C_MODEL'))

def stt_manifest(path=ROOT/'stt/manifest.h',names=('STT_ENGINE','STT_MODEL')):
    values=dict(re.findall(r'#define (STT_\w+) "?([0-9a-f]+)L?"?',Path(path).read_text()))
    return {name:(int(values[name+'_SIZE']),values[name+'_SHA256']) for name in names}

def stt_manifest_parakeet():
    return stt_manifest(ROOT/'stt/manifest_parakeet.h',('STT_B_ENGINE','STT_B_MODEL'))

def stt_manifest_tinyasr():
    return stt_manifest(ROOT/'stt/manifest_tinyasr.h',('STT_C_ENGINE','STT_C_MODEL'))

def stt_chunk(fd,kind,offset,chunk,key=None):
    _,nonce=challenge(fd)
    usb_link.transmit(fd,package(key or signing_key(),nonce,b'U',kind+offset.to_bytes(4,'big')+chunk))
    for line in receive(fd,time.monotonic()+90):
        if re.fullmatch(rb'LAB STT (PART [0-9]+|STORED [EMBNCO] [A-Z]+|ERROR [A-Z]+ [0-9]+)',line):
            return line.decode().split()[2:]
        if line in (b'LAB ERROR',b'LAB DENIED',b'LAB BUSY',b'LAB SIZE'):raise RuntimeError(line.decode())

def stt_install(fd,key=None,files=STT_FILES,manifest=None,progress=None):
    """Send engine and model in signed chunks. Only the pinned files are accepted."""
    import hashlib
    manifest=manifest or stt_manifest()
    state=None
    for kind,path,name in files:
        data=Path(path).read_bytes()
        if (len(data),hashlib.sha256(data).hexdigest())!=manifest[name]:
            raise RuntimeError(f'{Path(path).name} passt nicht zum gepinnten Manifest unter stt/.')
        offset=0
        while True:
            chunk=data[offset:offset+STT_CHUNK]
            answer=stt_chunk(fd,kind,offset,chunk,key)
            if answer[0]=='STORED':state=answer[2];break
            if answer[0]!='PART' or int(answer[1])!=offset+len(chunk):
                raise RuntimeError('LAB STT '+' '.join(answer))
            offset+=len(chunk)
            if progress:progress(Path(path).name,offset,len(data))
    return state

def stt_status(fd,load=False,key=None):
    _,nonce=challenge(fd)
    usb_link.transmit(fd,package(key or signing_key(),nonce,b'Q',b'L' if load else b''))
    for line in receive(fd,time.monotonic()+60):
        if line.startswith(b'LAB STT '):return line[8:].decode()
        if line in (b'LAB ERROR',b'LAB DENIED',b'LAB BUSY'):raise RuntimeError(line.decode())

# M12: threads of the Parakeet worker. 4 is the reference, the value survives a
# restart since 2.25. Whisper always uses 4.
STT_THREADS=(2,4,6)

def stt_threads(fd,count,key=None):
    if count not in STT_THREADS:raise RuntimeError('Erlaubt sind 2, 4 oder 6 Threads.')
    _,nonce=challenge(fd)
    usb_link.transmit(fd,package(key or signing_key(),nonce,b'Q',b'T'+str(count).encode()))
    for line in receive(fd,time.monotonic()+15):
        if line.startswith(b'LAB STT '):
            status=line[8:].decode()
            if stt_fields(status).get('threads_set')!=str(count):raise RuntimeError('Threadzahl nicht übernommen.')
            return status
        if line==b'LAB BUSY':raise RuntimeError('LAB BUSY. Auftrag beenden und Mikrofon schließen (INPUT ACTIVE).')
        if line==b'LAB ERROR':raise RuntimeError('Das installierte Image kennt den Threadvergleich noch nicht.')
        if line==b'LAB DENIED':raise RuntimeError(line.decode())

def stt_settle(fd,count,key=None,limit=75):
    """Set the threads as soon as a turn that is still running has ended."""
    end=time.monotonic()+limit
    while True:
        try:return stt_threads(fd,count,key)
        except RuntimeError as err:
            if not str(err).startswith('LAB BUSY') or time.monotonic()>=end:raise
        time.sleep(.5)

def stt_fields(status):
    return dict(re.findall(r'(\w+)=(\S+)',status))

# Fixed before the first measurement on the device. Same two sentences for
# every number of threads, each number once at every position.
COMPARE_SENTENCES=(('kurz','Zeig mir den Akku, aber nicht den Prozessor.'),
                   ('lang','Bitte erinnere mich morgen früh um acht Uhr an den Termin beim Zahnarzt in Freiburg.'))
COMPARE_ORDER=((4,2,6),(2,6,4),(6,4,2))
COMPARE_NUMBERS=('clip_ms','trim_ms','pause_ms','start_ms','load_ms','infer_ms','text_ms','show_ms','worker_ms',
                 'rss_kb','run_avail_mib','code')

def stt_compare(fd,out,key=None,ask=input,rounds=COMPARE_ORDER):
    """Guided comparison with TEXT ONLY. Only numbers and j/n are kept, no text, no audio."""
    import csv
    first=stt_fields(stt_status(fd,key=key))
    if 'threads_set' not in first:raise RuntimeError('Das installierte Image kennt den Threadvergleich noch nicht.')
    if first['engine']!='PARAKEET' or first['parakeet']!='READY':
        raise RuntimeError('Zuerst PARAKEET V3 unter SETTINGS / ENGINE auswählen und auf LOADED warten.')
    rows=[]
    total=sum(len(r) for r in rounds)*len(COMPARE_SENTENCES)
    out=Path(out);out.parent.mkdir(parents=True,exist_ok=True)
    print('Am Galaxy: CONTINUE OFFLINE, SETTINGS / SYSTEM TESTS / TEXT ONLY. INPUT auf ACTIVE.')
    print('Jeden Satz gleich laut und zügig vorlesen. Enter erst drücken, wenn der Text am Galaxy steht.')
    try:
        with out.open('w',newline='') as f:
            table=csv.writer(f)
            table.writerow(['nr','runde','threads','satz','richtig',*COMPARE_NUMBERS,'temp_vor','temp_nach'])
            for number,order in enumerate(rounds,1):
                for count in order:
                    for name,sentence in COMPARE_SENTENCES:
                        while True:
                            before=stt_fields(stt_settle(fd,count,key))
                            ask(f'\n[{len(rows)+1}/{total}] {count} Threads · TEXT ONLY antippen und sprechen:\n   {sentence}\nEnter, sobald der Text erscheint ')
                            now=stt_fields(stt_settle(fd,count,key))         # Enter pressed too early: wait
                            if int(now['runs'])==int(before['runs'])+1 and now['threads']==str(count) and now['last']=='PARAKEET':break
                            print('Kein einzelner neuer Lauf erkannt. Diesen Satz bitte wiederholen.')
                        right=ask('Text vollständig richtig? j/n ').strip().lower()[:1]
                        right=right if right in ('j','n') else '-'
                        warm=now['temp'].split('/')
                        rows.append({**now,'threads':count,'satz':name,'richtig':right})
                        table.writerow([len(rows),number,count,name,right,*(now[k] for k in COMPARE_NUMBERS),warm[0],warm[1]])
                        f.flush()
                        print(f'   Text nach {now["text_ms"]} ms, Rechnen {now["infer_ms"]} ms für {now["clip_ms"]} ms Audio, {int(warm[0])/10:.0f} auf {int(warm[1])/10:.0f} °C')
    finally:
        try:
            stt_settle(fd,int(first['threads_set']),key);print(f'\nVorheriger Wert {first["threads_set"]} Threads wieder eingestellt.')
        except (RuntimeError,TimeoutError,OSError):
            print(f'\nVorheriger Wert nicht bestätigt. ./lab.py stt-threads {first["threads_set"]} ausführen.')
    print(stt_compare_table(rows))
    print('Messwerte ohne Texte:',out)
    return rows

def stt_compare_table(rows):
    from statistics import median
    lines=['Threads Satz  Läufe richtig Fehler | Text ms Median/Max | Rechnen ms Median/Max | Rechnen je s Audio']
    for count in STT_THREADS:
        for name,_ in COMPARE_SENTENCES:
            part=[r for r in rows if r['threads']==count and r['satz']==name]
            good=[r for r in part if r['code']=='0']
            if not part:continue
            text=[int(r['text_ms']) for r in good] or [-1];infer=[int(r['infer_ms']) for r in good] or [-1]
            rate=[int(r['infer_ms'])*1000/max(1,int(r['clip_ms'])) for r in good] or [-1]
            lines.append(f'{count:>7} {name:5} {len(part):>5} {sum(r["richtig"]=="j" for r in part):>7} {len(part)-len(good):>6} | '
                         f'{median(text):>9.0f} / {max(text):<6} | {median(infer):>11.0f} / {max(infer):<7} | {median(rate):>8.0f} ms')
    return '\n'.join(lines)

# 2.21: does the microphone's switch-on sound keep the silence before speech?
LEAD_FIELDS=('floor','early','early_ms','first_ms','onset_ms')
LEAD_ORDER=('warten','sofort','warten','sofort','warten','sofort')

def stt_lead(fd,out,key=None,ask=input,order=LEAD_ORDER):
    """Six short TEXT ONLY recordings. Only numbers are kept, no text, no audio."""
    import csv
    first=stt_fields(stt_settle(fd,4,key))
    if 'lead' not in first:raise RuntimeError('Dafür wird Version 2.21 benötigt.')
    if first['engine']!='PARAKEET' or first['parakeet']!='READY':
        raise RuntimeError('Zuerst PARAKEET V3 unter SETTINGS / ENGINE auswählen und auf LOADED warten.')
    rows=[]
    out=Path(out);out.parent.mkdir(parents=True,exist_ok=True)
    print('Am Galaxy: SETTINGS / SYSTEM TESTS / TEXT ONLY. INPUT auf ACTIVE, ruhiger Raum.')
    how={'warten':'nach dem Antippen etwa 2 Sekunden still sein, dann sprechen','sofort':'antippen und sofort sprechen'}
    with out.open('w',newline='') as f:
        table=csv.writer(f)
        table.writerow(['nr','art','clip_ms','trim_ms','text_ms','infer_ms',*LEAD_FIELDS])
        for kind in order:
            while True:
                before=stt_fields(stt_settle(fd,4,key))
                ask(f'\n[{len(rows)+1}/{len(order)}] {how[kind]}:\n   Zeig mir den Akku.\nEnter, sobald der Text erscheint ')
                now=stt_fields(stt_settle(fd,4,key))
                if int(now['runs'])==int(before['runs'])+1 and now['last']=='PARAKEET' and now['code']=='0':break
                print('Kein einzelner neuer Lauf erkannt. Bitte wiederholen.')
            lead=dict(zip(LEAD_FIELDS,map(int,now['lead'].split('/'))))
            row={'art':kind,**{k:int(now[k]) for k in ('clip_ms','trim_ms','text_ms','infer_ms')},**lead}
            rows.append(row);table.writerow([len(rows),*row.values()]);f.flush()
            print(f'   Text nach {row["text_ms"]} ms, {row["trim_ms"]} ms Stille entfernt, Sprache ab {lead["onset_ms"]} ms, '
                  f'Raum {lead["floor"]}, Einschalten {lead["early"]} bis {lead["early_ms"]} ms')
    print('Messwerte ohne Texte:',out)
    return rows

def request(fd,mode,data=b'',key=None):
    state,nonce=challenge(fd)
    if mode=='status':return state
    action,expected={'run':(b'R',b'LAB SHOW'),'stop':(b'S',b'LAB STOP'),'recovery':(b'X',b'LAB RECOVERY')}[mode]
    payload=package(key or signing_key(),nonce,action,data)
    usb_link.transmit(fd,payload)
    started=False
    for line in receive(fd,time.monotonic()+8):
        if line==b'LAB START':started=True
        if line==expected and (started or mode!='run'):return line.decode()
        if line in (b'LAB EXIT',b'LAB DENIED',b'LAB SIZE',b'LAB BAD VIEW',b'LAB ERROR'):
            raise RuntimeError(line.decode())

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode',choices=['run','stop','status','recovery','scan','https','ai','storage','init-storage',
                                        'stt-install','stt-install-parakeet','stt-install-tinyasr','stt-status','stt-load',
                                        'stt-threads','stt-compare','stt-lead','camera-scan','camera-end','camera-log','screenshot','live','screen-on','screen-off','screen-status',*PROFILE,*ASSISTANT])
    parser.add_argument('file',nargs='?',default=ROOT/'apps/demo.c',help='Programm für run, 2, 4 oder 6 für stt-threads')
    parser.add_argument('--wait',type=int,default=5)
    parser.add_argument('--replace-key',action='store_true',help='Neuen API-Key verdeckt eingeben und bei Erfolg im Schlüsselbund ersetzen.')
    args=parser.parse_args()
    if args.replace_key and args.mode!='ai':parser.error('--replace-key nur mit ai')
    if args.mode=='stt-threads' and str(args.file) not in map(str,STT_THREADS):parser.error('stt-threads benötigt 2, 4 oder 6')
    if args.mode=='live':
        import live
        return live.show(lambda:usb_link.Port(connect(1)),signing_key())
    data=build(args.file) if args.mode=='run' else b''
    import wifi_join
    credentials=None
    if args.mode in ('https','ai','wifi-setup','scan'):
        fd=connect(args.wait)
        try:state=profile(fd,optional=args.mode!='wifi-setup')
        finally:os.close(fd)
        if args.mode=='wifi-setup':
            if state!='EMPTY':raise RuntimeError('Profil vorhanden. Zum Entfernen ./lab.py wifi-forget')
            data=setup_profile()
        elif state in ('LOCKED','CONNECTING'):
            raise RuntimeError('WLAN am Galaxy verbinden und auf ONLINE warten.')
        elif state=='ONLINE' and args.mode=='scan':
            raise RuntimeError('Vor dem Scan ./lab.py wifi-off ausführen.')
        elif args.mode!='scan' and state!='ONLINE':
            if state=='SAVED':raise RuntimeError('Gespeichertes WLAN mit ./lab.py wifi-connect verbinden.')
            credentials=wifi_join.prompt()
    try:
        if args.mode=='ai':
            import credentials as vault
            import getpass,warnings
            question=input('Frage an das Galaxy (Enter für Begrüßung) ').strip() or 'Greet the crew from a Galaxy S7 running Linux.'
            secret=None
            if not args.replace_key:
                try:secret=vault.load()
                except RuntimeError:pass
            entered=not secret
            if entered:
                with warnings.catch_warnings():
                    warnings.simplefilter('error',getpass.GetPassWarning)
                    secret=getpass.getpass('Neuer OpenAI API-Key (verdeckt, nach Erfolg im Schlüsselbund speichern) ').strip()
        fd=connect(args.wait)
        try:
            if args.mode=='ai':
                print(network(fd,'ai',credentials,api_key=secret,question=question))
                if entered:
                    vault.save(secret)
                    print('API-Key im Schlüsselbund gespeichert.')
            elif args.mode.startswith('screen-'):
                print(screen(fd,args.mode))
            elif args.mode=='ai-setup':
                setup_assistant(fd)
            elif args.mode=='clock':
                source,stamp=assistant(fd,'clock').split()
                print('RTC' if source=='R' else 'SYSTEM',stamp,'Differenz zum Rechner in Sekunden',int(stamp)-int(time.time()))
            elif args.mode in ASSISTANT:
                print('AI',assistant(fd,args.mode))
            elif args.mode in PROFILE:
                state=profile(fd,args.mode,data)
                print('WIFI',state)
                if state=='LOCKED':print('Altes Profil: PIN ein letztes Mal am Galaxy eingeben und OK antippen.')
            elif args.mode in ('stt-install','stt-install-parakeet','stt-install-tinyasr'):
                def show(name,done,total):print(f'\r{name} {done*100//total:3d} %',end='',flush=True)
                parakeet=args.mode=='stt-install-parakeet'
                tiny=args.mode=='stt-install-tinyasr'
                if parakeet:state=stt_install(fd,files=STT_FILES_B,manifest=stt_manifest_parakeet(),progress=show)
                elif tiny:state=stt_install(fd,files=STT_FILES_C,manifest=stt_manifest_tinyasr(),progress=show)
                else:state=stt_install(fd,progress=show)
                print('\nSTT',state)
                if parakeet:print('Ab dem nächsten Start vorausgewählt, sofort unter SETTINGS / ENGINE. Whisper Base bleibt installiert.')
                if tiny:print('Unter SETTINGS / SPEECH / ENGINE wählbar. Die Auswahl ändert sich nicht von selbst.')
            elif args.mode in ('stt-status','stt-load'):
                print('STT',stt_status(fd,args.mode=='stt-load'))
            elif args.mode=='stt-threads':
                print('STT',stt_threads(fd,int(args.file)))
            elif args.mode=='stt-lead':
                stt_lead(fd,ROOT/time.strftime('build/m12-galaxy/lead-%Y%m%d-%H%M%S.csv'))
            elif args.mode=='stt-compare':
                stt_compare(fd,ROOT/time.strftime('build/m12-galaxy/%Y%m%d-%H%M%S.csv'))
            elif args.mode=='screenshot':print('Screenshot gespeichert:',screenshot(fd))
            elif args.mode.startswith('camera-'):print(camera(fd,args.mode))
            elif args.mode in ('storage','init-storage'):
                identifier,free=storage(fd,args.mode=='init-storage')
                print(f'USERDATA / tp-phone   {free/1024:.2f} GiB frei   ID {identifier}')
            elif args.mode in ('scan','https'):
                print(network(fd,args.mode,credentials))
            else:
                print(request(fd,args.mode,data))
        finally:os.close(fd)
    finally:
        if credentials is not None:wifi_join.wipe(credentials)

if __name__=='__main__':
    try:main()
    except (RuntimeError,ValueError,OSError,subprocess.SubprocessError) as err:
        sys.exit(f'Galaxy – {err}')
