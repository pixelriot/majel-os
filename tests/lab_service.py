"""Use an independent test key and a PTY. No real device, flash, or signing key."""
from pathlib import Path
import os,pty,subprocess as sp,sys,tempfile,tty
sys.path.insert(0,str(Path.cwd()))
import lab

with tempfile.TemporaryDirectory() as work:
    root=Path(work)
    (root/'net-test').symlink_to(Path('tests/lab_net_fixture.py').resolve())
    key=lab.Ed25519PrivateKey.generate()
    (root/'lab-key.inc').write_text(','.join(map(str,key.public_key().public_bytes_raw())))
    sp.run(['cc','-Wall','-DLAB_TEST','-I'+work,'boot/lab.c','-lcrypto','-o',root/'service'],check=True)
    # M06a: answers count only after the worker ended cleanly. Own directory, own files.
    late=root/'late'
    late.mkdir()
    sp.run(['cc','-Wall','-Werror','-DLAB_TEST','-I'+work,'-Iboot','tests/lab_late.c','-lcrypto','-o',late/'test'],check=True)
    sp.run([late/'test'],cwd=late,check=True,timeout=120)
    (root/'test.c').write_text('#include <stdio.h>\nint main(){puts("CLEAR\\nTITLE TEST\\nTEXT LIVE\\nSHOW");fflush(stdout);getchar();}')
    sp.run(['cc',root/'test.c','-o',root/'test'],check=True)
    data=(root/'test').read_bytes()
    binary=[str(root/'service')]
    if '--arm' in sys.argv:
        sp.run(['bash','wifi/build-screen.sh','--lab-test',root],check=True)
        # A concurrent local STT test may rebuild lab-test with its own test key.
        import shutil
        shutil.copy2('build/lab-test',root/'service-arm')
        binary=['qemu-aarch64-static','-L',str(Path('build/wpa').resolve()),str(root/'service-arm')]
        data=lab.build('apps/demo.c')
    os.mkfifo(root/'touch-test')
    host,device=pty.openpty()
    tty.setraw(device)
    try:
        with sp.Popen(binary,stdin=device,cwd=root) as service:
            try:
                assert lab.request(host,'status')=='READY'
                def rejected(create,message,signer=key):
                    try:lab.storage(host,create,signer)
                    except RuntimeError as err:assert str(err)==message,str(err)
                    else:raise AssertionError('unsafe storage access')
                directory=root/'tp-phone'
                rejected(False,'LAB STORAGE ERROR EMPTY')
                rejected(True,'LAB DENIED',lab.Ed25519PrivateKey.generate())
                assert not directory.exists()
                other=root/'other'
                other.mkdir(mode=0o700)
                directory.symlink_to(other)
                rejected(True,'LAB STORAGE ERROR DIRECTORY')
                assert not list(other.iterdir())
                directory.unlink()
                directory.mkdir(mode=0o700)
                rejected(True,'LAB STORAGE ERROR MARKER')
                marker=directory/'lab-id'
                marker.symlink_to(root/'test')
                rejected(True,'LAB STORAGE ERROR MARKER')
                marker.unlink()
                directory.rmdir()
                ident,free=lab.storage(host,True,key)
                assert marker.read_bytes()==b'TPLAB01 '+ident.encode()
                assert marker.stat().st_mode&0o777==0o600
                before=marker.stat().st_mtime_ns
                assert lab.storage(host,False,key)[0]==ident==lab.storage(host,True,key)[0]
                assert marker.stat().st_mtime_ns==before
                print('Signed storage, symlink rejection and repeat read PASS')
                import time,struct,zlib
                def shot_pixels(path):
                    raw=path.read_bytes();at=raw.index(b'IDAT')
                    raw=zlib.decompress(raw[at+4:at+4+struct.unpack('>I',raw[at-4:at])[0]])
                    return [raw[y*4321+1:(y+1)*4321] for y in range(2560)]
                def shot_row(y):
                    return b''.join((0x102030 if y<1000 else x+y if y<1100 else (x*2654435761&0xffffffff)>>8 if y<1110 else
                                     0xff0000 if x<700 else 0x0000ff).to_bytes(3,'big') for x in range(1440))
                picture=lab.screenshot(host,key,root/'shots')
                assert picture.stat().st_mode&0o777==0o600
                rows=shot_pixels(picture)
                assert all(rows[y]==shot_row(y) for y in (0,999,*range(1000,1111),1111,2559)) and rows[5]==rows[0] and rows[2000]==rows[1110]
                try:lab.screenshot(host,lab.Ed25519PrivateKey.generate(),root/'denied')
                except RuntimeError as err:assert str(err)=='LAB DENIED'
                else:raise AssertionError('unsigned screenshot')
                # The copy is gone after the last row: rows need a new picture.
                _,nonce=lab.challenge(host)
                lab.usb_link.transmit(host,lab.package(key,nonce,b'V',b'R5'))
                assert b'LAB ERROR' in lab.receive(host,time.monotonic()+5)
                assert not (root/'denied').exists() and lab.request(host,'status',key=key)=='READY'
                # Announced on the display, once for the one accepted request.
                assert (root/'voice-test').read_bytes()==b'N'
                (root/'voice-test').unlink()
                print('Signed screenshot, exact pixels, announced, copy dropped PASS')
                # The power key over USB: signed, a recording ends, no scan in the dark.
                assert lab.screen(host,'screen-status',key)=='SCREEN ON'
                try:lab.screen(host,'screen-off',lab.Ed25519PrivateKey.generate())
                except RuntimeError as err:assert str(err)=='LAB DENIED'
                else:raise AssertionError('unsigned screen command')
                (root/'touch-test').write_bytes(bytes([3]));time.sleep(.5)
                assert (root/'voice-test').read_bytes()==b'+'
                assert lab.screen(host,'screen-off',key)==lab.screen(host,'screen-status',key)=='SCREEN OFF'
                assert (root/'voice-test').read_bytes()==b'+-'
                try:lab.camera(host,'camera-scan',key)
                except RuntimeError as err:assert str(err)=='LAB BUSY'
                else:raise AssertionError('scan behind a dark display')
                assert lab.screen(host,'screen-on',key)=='SCREEN ON'
                (root/'touch-test').write_bytes(bytes([59]));time.sleep(.3)
                assert lab.screen(host,'screen-status',key)=='SCREEN OFF'
                (root/'touch-test').write_bytes(bytes([59]));time.sleep(.3)
                assert lab.screen(host,'screen-status',key)=='SCREEN ON'
                assert (root/'voice-test').read_bytes()==b'+-'
                (root/'voice-test').unlink()
                print('Power key and signed screen command: recording ends, no scan, on again PASS')
                # 2.40: nothing is handed out in the dark, neither a new picture nor the rest of one.
                def refused(directory):
                    try:lab.screenshot(host,key,directory)
                    except RuntimeError as err:assert str(err)=='LAB ERROR',err
                    else:raise AssertionError('screenshot of a dark display')
                    assert not directory.exists(),'incomplete picture saved'
                assert lab.screen(host,'screen-off',key)=='SCREEN OFF'
                refused(root/'dark')
                assert not (root/'voice-test').exists()
                assert lab.screen(host,'screen-on',key)=='SCREEN ON'
                # Switched off between two requests for rows, and on again before the next one.
                ask,step=lab.challenge,[]
                def interrupted(fd,*args,**named):
                    step.append(1)
                    if len(step)==3:
                        lab.challenge=ask
                        assert lab.screen(host,'screen-off',key)=='SCREEN OFF'
                        if again:assert lab.screen(host,'screen-on',key)=='SCREEN ON'
                    return ask(fd,*args,**named)
                for again in (0,1):
                    step.clear();lab.challenge=interrupted
                    try:refused(root/'half')
                    finally:lab.challenge=ask
                    assert len(step)==3
                    assert lab.screen(host,'screen-on',key)=='SCREEN ON'
                (root/'voice-test').unlink()
                assert shot_pixels(lab.screenshot(host,key,root/'light'))==rows
                assert (root/'voice-test').read_bytes()==b'N'
                (root/'voice-test').unlink()
                print('Screenshot in the dark refused, copy wiped, no partial file, announced again with the light PASS')
                # The driver refuses to light the panel: OFF until a later try works.
                assert lab.screen(host,'screen-off',key)=='SCREEN OFF'
                (root/'unblank-fail').touch()
                assert lab.screen(host,'screen-on',key)==lab.screen(host,'screen-status',key)=='SCREEN OFF'
                (root/'touch-test').write_bytes(bytes([59]));time.sleep(.3)
                assert lab.screen(host,'screen-status',key)=='SCREEN OFF'
                refused(root/'dark')
                (root/'unblank-fail').unlink()
                assert lab.screen(host,'screen-on',key)==lab.screen(host,'screen-status',key)=='SCREEN ON'
                print('Refused wake-up stays OFF over USB, next try works PASS')
                marks=root/'voice-test'
                def voice(byte,expected):
                    with (root/'touch-test').open('wb',buffering=0) as taps:
                        taps.write(bytes([byte]))
                    for _ in range(10):
                        time.sleep(.1)
                        if marks.exists() and marks.read_bytes()==expected:break
                    time.sleep(.3)
                    assert (marks.read_bytes() if marks.exists() else b'')==expected,(byte,expected)
                voice(3,b'+')
                voice(3,b'+')
                voice(4,b'+.')
                voice(3,b'+.+')
                assert lab.request(host,'run',data,key)=='LAB SHOW'
                assert marks.read_bytes()==b'+.+-'
                voice(3,b'+.+-')
                assert lab.request(host,'stop',key=key)=='LAB STOP'
                print('Push-to-talk gating, cancel and program abort PASS')
                for action in ('run','status','run','stop','status'):
                    expected={'run':'LAB SHOW','stop':'LAB STOP','status':'LIVE' if (root/'program').exists() else 'READY'}
                    assert lab.request(host,action,data if action=='run' else b'',key)==expected[action]
                assert not (root/'program').exists()
                import wifi_join
                assert lab.request(host,'run',data,key)=='LAB SHOW'
                for mode in ('scan','https','scan'):
                    assert lab.network(host,mode,wifi_join.join_packet('abc','password'),key)=='WIFI PASS'
                    assert lab.request(host,'status')=='LIVE'
                import io,contextlib
                log=io.StringIO()
                with contextlib.redirect_stdout(log):
                    assert lab.network(host,'ai',wifi_join.join_packet('abc','password'),key,'sk-fixtureonly','hello')=='WIFI PASS'
                assert 'HTTP 200' in log.getvalue() and 'HELLO GALAXY' not in log.getvalue()
                assert lab.request(host,'status')=='LIVE'
                try:lab.network(host,'https',wifi_join.join_packet('wrong','password'),key)
                except RuntimeError as err:assert str(err)=='LAB NET FAIL'
                else:raise AssertionError()
                assert lab.request(host,'status')=='LIVE'
                def wifi(action='status',payload=b''):
                    return lab.profile(host,'wifi-'+action,payload,key)
                creds=wifi_join.join_packet('abc','password')
                for bad in ('','123','12345','12345678','12a4','１２３４'):
                    try:lab.seal(creds,bad)
                    except RuntimeError:pass
                    else:raise AssertionError(bad)
                blob=lab.seal(creds,'0123')
                assert len(blob)==187 and b'616263' not in blob
                assert wifi()=='EMPTY' and wifi('setup',blob)=='LOCKED'
                stored=directory/'wifi.v1'
                assert stored.read_bytes()==blob and stored.stat().st_mode&0o777==0o600
                try:wifi('setup',blob)
                except RuntimeError:pass
                else:raise AssertionError()
                assert wifi('off')=='SAVED' and wifi('connect')=='LOCKED'
                voice(3,b'+.+-')
                with (root/'touch-test').open('wb',buffering=0) as taps:
                    taps.write(bytes([10]*4+[21]))
                    time.sleep(1)
                    assert wifi()=='LOCKED'
                    time.sleep(2.5)
                    taps.write(bytes([20,10,11,21,12,21]))
                    for _ in range(60):
                        time.sleep(.1)
                        if wifi()=='ONLINE':break
                    assert wifi()=='ONLINE'
                    assert lab.network(host,'https',None,key)=='WIFI PASS'
                    assert lab.network(host,'ai',None,key,'sk-fixtureonly','hello')=='WIFI PASS'
                    # The PIN was asked once: same record, now with the public code.
                    from cryptography.hazmat.primitives.kdf.scrypt import Scrypt
                    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
                    def opened(blob,pin):
                        k=Scrypt(salt=blob[8:24],length=32,n=32768,r=8,p=1).derive(pin.encode())
                        return AESGCM(k).decrypt(blob[24:36],blob[36:],blob[:8])
                    current=stored.read_bytes()
                    assert current!=blob and len(current)==187 and opened(current,lab.OPEN_PIN)==opened(blob,'0123')
                    assert stored.stat().st_mode&0o777==0o600
                    assert wifi('off')=='SAVED' and wifi('connect')=='CONNECTING'
                    for _ in range(60):
                        time.sleep(.1)
                        if wifi()=='ONLINE':break
                    assert wifi()=='ONLINE' and wifi('forget')=='EMPTY'
                    assert not stored.exists() and marker.stat().st_mtime_ns==before
                print('Encrypted WLAN, keypad, repeated HTTPS/AI and forget PASS')
                assert lab.request(host,'stop',key=key)=='LAB STOP'
                try:lab.request(host,'run',data,lab.Ed25519PrivateKey.generate())
                except RuntimeError as err:assert str(err)=='LAB DENIED'
                else:raise AssertionError()
                _,nonce=lab.challenge(host)
                lab.usb_link.transmit(host,lab.package(key,nonce,b'R',data)[:85])
                assert lab.request(host,'status')=='READY'
                magic=b'MAJEL01\0'
                salt,iv=os.urandom(16),os.urandom(12)
                secret=Scrypt(salt=salt,length=32,n=32768,r=8,p=1).derive(b'12345678')
                legacy=magic+salt+iv+AESGCM(secret).encrypt(iv,(b'AUTO '+creds[6:-1]).ljust(135,b'\0'),magic)
                stored.write_bytes(legacy)
                stored.chmod(0o600)
                assert wifi('connect')=='LOCKED'
                old=[10,11,12,13,14,15,16,17,21]
                def wait_state(state):
                    for _ in range(100):
                        time.sleep(.1)
                        if wifi()==state:return
                    raise AssertionError(state)
                with (root/'touch-test').open('wb',buffering=0) as taps:
                    taps.write(bytes(old[:-1]+[22]))
                    wait_state('SAVED')
                    assert stored.read_bytes()==legacy
                    assert wifi('connect')=='LOCKED'
                    taps.write(bytes(old))
                    wait_state('ONLINE')
                    assert stored.read_bytes().startswith(b'MAJEL02\0')
                def ai(mode='ai-status',payload=b''):
                    return lab.assistant(host,mode,payload,key)
                wifi_only=stored.read_bytes()
                assert ai()=='EMPTY'
                def provision(pin):
                    payload=lab.seal_assistant('sk-fixtureonly',pin,ai('clock'))
                    assert b'sk-fixtureonly' not in payload and len(payload)==586
                    assert ai('ai-setup',payload)=='PENDING'
                    wait_state('ONLINE')
                provision('1111')
                assert stored.read_bytes()==wifi_only and ai()=='EMPTY'
                provision(lab.OPEN_PIN)
                assert ai()=='READY' and stored.read_bytes().startswith(wifi_only+b'MAJELAI')
                assert b'sk-fixtureonly' not in stored.read_bytes()
                assert not (root/'touch-requests').exists()
                # Signed recovery also with a panel that stays off.
                assert lab.screen(host,'screen-off',key)=='SCREEN OFF'
                (root/'unblank-fail').touch()
                assert lab.screen(host,'screen-on',key)=='SCREEN OFF'
                assert lab.request(host,'recovery',key=key)=='LAB RECOVERY'
                assert service.wait(timeout=2)==0
                (root/'unblank-fail').unlink()
                with sp.Popen(binary,stdin=device,cwd=root) as restarted:
                    try:
                        with (root/'touch-test').open('wb',buffering=0) as taps:
                            wait_state('ONLINE')
                            assert ai()=='READY'
                            taps.write(bytes([1,2,2]))
                            for _ in range(50):
                                if (root/'touch-requests').exists():break
                                time.sleep(.1)
                            time.sleep(.6)
                            assert (root/'touch-requests').read_bytes()==b'+'
                            # A waiting reader must never stall USB or CANCEL.
                            (root/'block-upload').touch()
                            (root/'finish-clip').touch()
                            taps.write(bytes([5,5]))
                            for _ in range(50):
                                if (root/'blocked').exists():break
                                time.sleep(.1)
                            assert (root/'blocked').exists()
                            assert ai()=='READY'
                            taps.write(bytes([6]))
                            time.sleep(.4)
                            (root/'block-upload').unlink()
                            assert not (root/'uploads').exists()
                            for count in (1,2):
                                (root/'finish-clip').touch()
                                taps.write(bytes([5,5]))
                                for _ in range(50):
                                    if marks.read_bytes().count(b'T')==count:break
                                    time.sleep(.1)
                                assert marks.read_bytes().count(b'T')==count
                                assert (root/'uploads').read_bytes()==b'+'*count
                            print('Transcription pipe, cancel, restart and full 320044-byte payload PASS')
                            # ASK BY VOICE: transcript, local view or exactly one question.
                            screen=root/'screen-test'
                            def shown():return screen.read_text(encoding='latin-1').splitlines() if screen.exists() else []
                            def questions():
                                q=root/'questions'
                                return q.read_text().splitlines() if q.exists() else []
                            def contexts():
                                c=root/'contexts'
                                return c.read_text().splitlines() if c.exists() else []
                            def until(test,what,tries=80):
                                for _ in range(tries):
                                    if test():return
                                    time.sleep(.1)
                                raise AssertionError((what,shown()[-4:],questions()))
                            def workers():
                                # Children of the service other than the resident Wi-Fi session.
                                kids=0
                                for stat in Path('/proc').glob('[0-9]*/stat'):
                                    try:fields=stat.read_text().rsplit(')',1)[1].split()
                                    except OSError:continue
                                    if int(fields[1])==restarted.pid:kids+=1
                                return kids-1
                            def ask(text,taps_bytes=bytes([7])):
                                until(lambda:workers()<=0,'idle before asking')
                                (root/'stt-say').write_text(text)
                                (root/'finish-clip').touch()
                                taps.write(taps_bytes)
                            def states():
                                f=root/'states'
                                return f.read_text().splitlines() if f.exists() else []
                            def call(record):(root/'answer-call').write_text(record)
                            def work():
                                # Last composition the renderer got: state record and stopwatch ms.
                                lines=[l for l in shown() if l.startswith('WORKSPACE ')]
                                if not lines:return None,-1
                                *record,ms=lines[-1][10:].split(' ')
                                return ' '.join(record),int(ms)
                            def tap_and_wait(byte,test,what):
                                taps.write(bytes([byte]));until(test,what)
                            seen=len(shown())
                            ask('Warum ist der Himmel blau?',bytes([7,7]))
                            until(lambda:'QA DIE ANTWORT 1' in shown(),'first answer')
                            assert shown()[seen:]==['ASKING WARUM IST DER HIMMEL BLAU?','QA DIE ANTWORT 1']
                            assert questions()==['Warum ist der Himmel blau?'] and contexts()==['-']
                            assert states()==['S1 - balanced green empty'],states()
                            # M10 demo with simulated function calls from the model.
                            call('stopwatch start')
                            ask('Computer, starte eine Stoppuhr.')
                            until(lambda:work()[0]=='S1 stopwatch balanced green running','stopwatch started')
                            assert states()[-1]=='S1 - balanced green empty'
                            call('display stopwatch,battery balanced keep')
                            ask('Zeig mir darunter den Akku.')
                            until(lambda:work()[0]=='S1 stopwatch,battery balanced green running','battery below')
                            assert states()[-1]=='S1 stopwatch balanced green running'
                            call('display stopwatch focus_first keep')
                            ask('Mach die Uhr größer und lass den Akku weg.')
                            until(lambda:work()[0]=='S1 stopwatch focus_first green running','clock larger')
                            assert states()[-1]=='S1 stopwatch,battery balanced green running'
                            assert contexts()[-1]==('Warum ist der Himmel blau? | Die Antwort 1. | Computer, starte eine Stoppuhr. | Done: stopwatch start. | '
                                'Zeig mir darunter den Akku. | Done: display stopwatch,battery balanced keep.'),contexts()[-1]
                            call('display stopwatch focus_first orange')
                            ask('Jetzt orange.')
                            until(lambda:work()[0]=='S1 stopwatch focus_first orange running','orange')
                            before=work()[1]
                            assert not any(l.startswith(('QA','ANSWER','VIEW ')) for l in shown()[seen+2:]),shown()[seen:]
                            # Home clears composition and conversation, the stopwatch keeps running.
                            tap_and_wait(31,lambda:work()[0]=='S1 - balanced green running','home keeps the watch')
                            assert shown()[-2]=='SHELL HOME'
                            time.sleep(1.1)
                            call('stopwatch show')
                            ask('Zeig mir die Stoppuhr wieder.')
                            until(lambda:work()[0]=='S1 stopwatch balanced green running','same watch again')
                            assert work()[1]>=before+1000 and contexts()[-1]=='-' and states()[-1]=='S1 - balanced green running'
                            assert len(questions())==6
                            print('M10 demo: start, battery below, larger, orange, Home keeps the running watch, show again PASS')
                            # Touch keys run the same handler; invalid transitions only add a note.
                            tap_and_wait(34,lambda:work()[0].endswith(' paused'),'pause key')
                            paused=work()[1]
                            time.sleep(.5)
                            tap_and_wait(36,lambda:work()[0].endswith(' empty'),'reset key')
                            assert work()[1]==0 and paused>0
                            tap_and_wait(33,lambda:work()[0].endswith(' running'),'start key')
                            tap_and_wait(36,lambda:shown()[-1]=='NOTE PAUSE BEFORE RESET','reset needs pause')
                            assert work()[0].endswith(' running')
                            tap_and_wait(31,lambda:work()[0]=='S1 - balanced green running','home again')
                            tap_and_wait(37,lambda:work()[0]=='S1 stopwatch balanced green running','desktop time opens the watch')
                            assert len(questions())==6
                            print('Stopwatch keys, reset only when paused, note without reset, desktop time value PASS')
                            (root/'answer-call').unlink()
                            ask('Wie spät ist es in Tokio?')
                            until(lambda:'QA DIE ANTWORT 7' in shown(),'text answer after calls')
                            # The second Home above cleared the conversation again.
                            assert 'ASKING WIE SP\xc4T IST ES IN TOKIO?' in shown() and contexts()[-1]=='-',contexts()[-1]
                            assert work()[0]=='S1 stopwatch balanced green running'
                            # The service checks the record again: an invalid one runs nothing.
                            kept=work()
                            call('stopwatch stop')
                            ask('Halt die Uhr an.')
                            until(lambda:'ANSWER INVALID ANSWER' in shown(),'invalid record')
                            (root/'answer-call').unlink()
                            assert work()[0]==kept[0]
                            # A model text that looks like the old command is only text.
                            (root/'answer-view').write_text('VIEW BATTERY RED')
                            ask('Und jetzt bitte die Energie in Rot')
                            until(lambda:'QA VIEW BATTERY RED' in shown(),'old command stays text')
                            (root/'answer-view').unlink()
                            assert work()[0]==kept[0]
                            assert contexts()[-1]=='Wie spät ist es in Tokio? | Die Antwort 7.',contexts()[-1]
                            assert 'FOLLOW-UP UND JETZT BITTE DIE ENERGIE IN ROT' in shown()
                            (root/'short-context').touch()
                            time.sleep(1.5)
                            ask('Neues Thema?')
                            until(lambda:'QA DIE ANTWORT 10' in shown(),'expired context')
                            (root/'short-context').unlink()
                            assert contexts()[-1]=='-' and 'ASKING NEUES THEMA?' in shown()
                            print('Invalid record rejected by the service, old VIEW text without rights, context expiry PASS')
                            (root/'answer-wait').touch()
                            ask('Wie hoch ist der Mount Everest?')
                            until(lambda:(root/'answer-waiting').exists(),'waiting answer')
                            assert workers()==1
                            taps.write(bytes([8]))
                            until(lambda:'ANSWER QUESTION CANCELLED' in shown(),'cancel')
                            until(lambda:workers()==0,'worker gone')
                            (root/'answer-wait').unlink();(root/'answer-waiting').unlink()
                            ask('   ')
                            until(lambda:'ANSWER NO TRANSCRIPT' in shown(),'empty transcript')
                            (root/'answer-error').touch()
                            ask('Was kostet ein Kaffee?')
                            until(lambda:'ANSWER API LIMIT REACHED' in shown(),'API error')
                            (root/'answer-error').unlink()
                            time.sleep(1)
                            assert len(questions())==12 and not any('QA' in l for l in shown()[-3:])
                            assert workers()==0 and ai()=='READY'
                            print('Cancel while answering, empty transcript, API error without retry PASS')
                            (root/'short-limit').touch()
                            (root/'answer-wait').touch()
                            ask('Wie alt ist die Erde?')
                            until(lambda:'ANSWER NO RESPONSE IN TIME' in shown(),'answer timeout')
                            until(lambda:workers()==0,'worker after timeout')
                            (root/'answer-wait').unlink();(root/'answer-waiting').unlink()
                            (root/'blocked').unlink(missing_ok=True)
                            (root/'block-upload').touch()
                            ask('Hallo')
                            until(lambda:shown().count('ANSWER NO RESPONSE IN TIME')==2 and (root/'blocked').exists(),'upload timeout')
                            until(lambda:workers()==0,'worker after upload timeout')
                            (root/'block-upload').unlink();(root/'blocked').unlink();(root/'short-limit').unlink()
                            assert len(questions())==13 and ai()=='READY'
                            print('Answer and transcription time limits PASS')
                            (root/'answer-wait').touch()
                            ask('Wo liegt Köln?')
                            until(lambda:(root/'answer-waiting').exists(),'waiting answer')
                            (root/'drop-wifi').touch()
                            until(lambda:'ANSWER WIFI DISCONNECTED' in shown(),'wifi loss')
                            until(lambda:workers()==-1,'no processes left')
                            (root/'answer-wait').unlink();(root/'answer-waiting').unlink()
                            assert ai()!='READY'
                            taps.write(bytes([7]))
                            until(lambda:shown()[-1]=='NOTE NEEDS WIFI AND API KEY','offline ask offers the stopwatch')
                            assert work()[0]=='S1 stopwatch balanced green running'
                            taps.write(bytes([2]))
                            wait_state('ONLINE')
                            assert ai()=='READY'
                            ask('Bist du wieder da?')
                            until(lambda:'QA DIE ANTWORT 15' in shown(),'answer after unlock')
                            # Without a PIN the talk goes on; the cut question is not in it.
                            assert contexts()[-1]!='-' and 'Köln' not in contexts()[-1],contexts()[-1]
                            (root/'stt-say').unlink()
                            print('Wi-Fi loss while answering, no leftover worker, unlock again PASS')
                            # M06a: AI TEXT is already in the pipe, then the job stops or fails.
                            # Neither text nor view may appear, the context stays as it was.
                            def late(mode,stop,expected):
                                (root/'answer-late').write_text(mode)
                                seen=len(shown())
                                ask('Wie heisst der groesste Mond?')
                                until(lambda:(root/'answer-waiting').exists(),'late answer sent')
                                time.sleep(.2)
                                stop()
                                until(lambda:expected in shown()[seen:],expected)
                                until(lambda:workers()<=0,'worker after '+expected)
                                (root/'answer-late').unlink();(root/'answer-waiting').unlink()
                                time.sleep(.3)
                                # Home shows the cleared composition after SHELL HOME.
                                rest=[l for l in shown()[seen:] if not l.startswith('WORKSPACE S1 - ')]
                                assert rest[-1]==expected and not any(l.startswith(('QA','VIEW','WORKSPACE')) for l in rest),rest
                            late('wait',lambda:taps.write(bytes([8])),'ANSWER QUESTION CANCELLED')
                            late('fail',lambda:None,'ANSWER REQUEST FAILED / TRY AGAIN')
                            (root/'short-limit').touch()
                            late('wait',lambda:None,'ANSWER NO RESPONSE IN TIME')
                            (root/'short-limit').unlink()
                            call('stopwatch pause')
                            late('wait',lambda:taps.write(bytes([8])),'ANSWER QUESTION CANCELLED')
                            late('fail',lambda:None,'ANSWER REQUEST FAILED / TRY AGAIN')
                            (root/'answer-call').unlink()
                            assert work()[0]=='S1 stopwatch balanced green running'
                            seen=len(shown())
                            count=len(questions())+1
                            ask('Und was noch?')
                            until(lambda:'QA DIE ANTWORT %d'%count in shown(),'follow-up after late answers')
                            assert shown()[seen:]==['FOLLOW-UP UND WAS NOCH?','QA DIE ANTWORT %d'%count],shown()[seen:]
                            assert contexts()[-1].endswith('Bist du wieder da? | Die Antwort 15.'),contexts()[-1]
                            late('wait',lambda:(root/'drop-wifi').touch(),'ANSWER WIFI DISCONNECTED')
                            until(lambda:workers()==-1,'no processes after late Wi-Fi loss')
                            taps.write(bytes([2]))
                            wait_state('ONLINE')
                            ask('Bist du wieder da?')
                            until(lambda:'QA DIE ANTWORT %d'%(count+2) in shown(),'answer after late Wi-Fi loss')
                            assert contexts()[-1]!='-',contexts()[-1]
                            print('Late answer after cancel, error exit, timeout, view and Wi-Fi loss discarded, follow-up PASS')
                            late('wait',lambda:taps.write(bytes([31])),'SHELL HOME')
                            # M07 active listening, M08 spoken replies. The renderer is
                            # simulated in LAB_TEST, see boot/lab.c: 'wake-clip' stands
                            # for "Computer" plus an instruction, marks W/L/H/R/w/S.
                            def m():return marks.read_bytes()
                            def tail(start):return m()[start:]
                            def speeches():
                                f=root/'speeches'
                                return f.read_text().splitlines() if f.exists() else []
                            def heard(text):
                                until(lambda:workers()<=0,'idle before the word')
                                (root/'stt-say').write_text(text)
                                (root/'wake-clip').touch()
                            start=len(m());seen=len(shown());q=len(questions())
                            taps.write(bytes([23]))
                            until(lambda:tail(start)==b'LW','teach and listen')
                            # STOP in the same pass as a finished instruction: the
                            # hook creates 'wake-clip' while the tap is read.
                            (root/'stop-race').touch()
                            taps.write(bytes([24]))
                            until(lambda:tail(start)==b'LWw','stop wins')
                            time.sleep(.5)
                            assert tail(start)==b'LWw' and len(questions())==q and workers()<=0,tail(start)
                            assert (root/'wake-clip').exists() and shown()[seen:]==[],shown()[seen:]
                            (root/'stop-race').unlink();(root/'wake-clip').unlink()
                            start=len(m())
                            taps.write(bytes([23,23]))
                            until(lambda:tail(start)==b'W','listen once')
                            heard('Warum ist der Himmel blau?')
                            until(lambda:tail(start).endswith(b'R'),'answer and listen again')
                            assert tail(start)==b'WHAQR' and len(questions())==q+1,tail(start)
                            call('display ram balanced keep')
                            heard('Zeig mir den RAM')
                            until(lambda:tail(start).endswith(b'HAVR'),'fluent view command')
                            (root/'answer-call').unlink()
                            assert len(questions())==q+2 and work()[0]=='S1 ram balanced green running'
                            print('Active listening: teach, STOP before a finished instruction, command, answer, view, listen again, no double start PASS')
                            # Errors end the mode. Nothing is sent afterwards.
                            (root/'answer-error').touch()
                            heard('Was kostet ein Kaffee?')
                            until(lambda:tail(start).endswith(b'w'),'error ends listening')
                            assert 'ANSWER API LIMIT REACHED' in shown() and len(questions())==q+3
                            (root/'answer-error').unlink()
                            (root/'wake-clip').touch()
                            time.sleep(.5)
                            assert (root/'wake-clip').exists() and len(questions())==q+3 and tail(start).endswith(b'w')
                            (root/'wake-clip').unlink()
                            # Cancelling a question keeps listening.
                            taps.write(bytes([23]))
                            until(lambda:tail(start).endswith(b'W'),'listen again')
                            (root/'answer-wait').touch()
                            heard('Wie hoch ist der Mount Everest?')
                            until(lambda:(root/'answer-waiting').exists(),'waiting answer')
                            taps.write(bytes([8]))
                            until(lambda:tail(start).endswith(b'R'),'cancel keeps listening')
                            until(lambda:workers()<=0,'worker after cancel')
                            (root/'answer-wait').unlink();(root/'answer-waiting').unlink()
                            assert 'ANSWER QUESTION CANCELLED' in shown()
                            print('Errors end listening without further requests, cancel keeps it PASS')
                            # Spoken replies: synthesis once, playback, listen again.
                            taps.write(bytes([25]))
                            until(lambda:tail(start).endswith(b'S'),'spoken replies')
                            seen=len(shown());q=len(questions())
                            heard('Wie hoch ist der Kölner Dom?')
                            until(lambda:any(l.startswith('SPEAK ') for l in shown()[seen:]),'reply audio')
                            n=len(questions())
                            assert shown()[seen:][-1]=='SPEAK 48000 3412' and speeches()[-1]=='Die Antwort %d.'%n,(shown()[seen:],speeches())
                            assert not tail(start).endswith(b'R')
                            (root/'speak-end').touch()
                            until(lambda:tail(start).endswith(b'R'),'listen after the reply')
                            assert shown()[-1]=='SPEECH DONE' and len(speeches())==1
                            # A tap stops synthesis; audio already in the pipe is dropped.
                            (root/'tts-mode').write_text('late')
                            seen=len(shown())
                            heard('Und wie alt ist er?')
                            until(lambda:(root/'tts-waiting').exists(),'synthesis running')
                            time.sleep(.2)
                            taps.write(bytes([28]))
                            until(lambda:'SPEECH CANCELLED' in shown()[seen:],'synthesis cancelled')
                            until(lambda:workers()<=0,'no synthesis worker')
                            until(lambda:tail(start).endswith(b'R'),'listen after cancel')
                            time.sleep(.3)
                            assert not any(l.startswith('SPEAK ') for l in shown()[seen:]),shown()[seen:]
                            (root/'tts-waiting').unlink()
                            # Synthesis error: text stays, listening ends, no retry.
                            (root/'tts-mode').write_text('fail')
                            seen=len(shown());k=len(speeches())
                            heard('Und warum?')
                            until(lambda:tail(start).endswith(b'w'),'synthesis error ends listening')
                            time.sleep(.3)
                            assert shown()[seen:][-2:]==['SPEECH WAIT','SPEECH FAILED'],shown()[seen:]
                            assert len(speeches())==k+1 and not any(l.startswith('ANSWER') for l in shown()[seen:])
                            (root/'tts-mode').unlink()
                            # Speaker error: same.
                            (root/'speaker-fail').touch()
                            taps.write(bytes([23]))
                            until(lambda:tail(start).endswith(b'W'),'listen again')
                            heard('Noch eine Frage?')
                            until(lambda:tail(start).endswith(b'w'),'speaker error ends listening')
                            assert shown()[-1]=='SPEECH SPEAKER FAILED'
                            (root/'speaker-fail').unlink()
                            print('Spoken reply, stop with late audio, synthesis and speaker errors PASS')
                            # SPOKEN now follows the explicit preference in either input mode.
                            seen=len(shown())
                            ask('Wie weit ist der Mond entfernt?')
                            until(lambda:any(l.startswith('SPEAK ') for l in shown()[seen:]),'spoken passive answer')
                            taps.write(bytes([28]))
                            until(lambda:shown()[-1]=='SPEECH STOPPED','stop passive playback')
                            taps.write(bytes([25]))
                            until(lambda:tail(start).endswith(b's'),'select text replies')
                            print('Passive spoken reply and return to text PASS')
                            # READ ALOUD on request in passive mode, stop while playing.
                            seen=len(shown())
                            ask('Wie heisst die Hauptstadt von Frankreich?')
                            until(lambda:any(l.startswith('QA ') for l in shown()[seen:]),'passive answer')
                            assert not any(l.startswith('SPEAK') for l in shown()[seen:])
                            taps.write(bytes([27,27]))
                            until(lambda:any(l.startswith('SPEAK ') for l in shown()[seen:]),'read aloud')
                            time.sleep(.3)
                            assert sum(l.startswith('SPEAK ') for l in shown()[seen:])==1
                            taps.write(bytes([28]))
                            until(lambda:shown()[-1]=='SPEECH STOPPED','stop playback')
                            print('Read aloud on request, double tap, stop at once PASS')
                            # Program start and Wi-Fi loss end listening.
                            taps.write(bytes([23]))
                            until(lambda:tail(start).endswith(b'W'),'listen before program')
                            assert lab.request(host,'run',data,key)=='LAB SHOW'
                            until(lambda:tail(start).endswith(b'w'),'program ends listening')
                            assert lab.request(host,'stop',key=key)=='LAB STOP'
                            taps.write(bytes([23]))
                            until(lambda:tail(start).endswith(b'W'),'listen before Wi-Fi loss')
                            (root/'drop-wifi').touch()
                            until(lambda:'ANSWER WIFI DISCONNECTED / LISTENING OFF' in shown(),'Wi-Fi loss ends listening')
                            assert tail(start).endswith(b'w')
                            until(lambda:workers()==-1,'no processes after Wi-Fi loss')
                            taps.write(bytes([23]))
                            until(lambda:'ANSWER LISTENING NEEDS WIFI AND API KEY' in shown(),'offline listening refused')
                            taps.write(bytes([2]))
                            wait_state('ONLINE')
                            assert ai()=='READY'
                            q=len(questions())
                            ask('Bist du wieder da?')
                            until(lambda:'QA DIE ANTWORT %d'%(q+1) in shown(),'answer after unlock')
                            assert not tail(start).endswith(b'W')
                            print('Program start and Wi-Fi loss end listening, offline refused PASS')
                            def leftovers():
                                alive=[]
                                for cwd in Path('/proc').glob('[0-9]*/cwd'):
                                    try:
                                        if cwd.resolve()==root.resolve():alive.append(cwd.parent.name)
                                    except OSError:pass
                                return alive
                            (root/'answer-wait').touch()
                            before=len(shown())
                            ask('Wie weit ist der Mond entfernt?')
                            until(lambda:(root/'answer-waiting').exists(),'waiting answer')
                            assert lab.request(host,'recovery',key=key)=='LAB RECOVERY'
                            assert restarted.wait(timeout=3)==0
                            until(lambda:not leftovers(),'processes after recovery')
                            (root/'answer-wait').unlink();(root/'answer-waiting').unlink()
                            assert shown()[before:]==['FOLLOW-UP WIE WEIT IST DER MOND ENTFERNT?'],shown()[before-3:]
                            restarted=sp.Popen(binary,stdin=device,cwd=root)
                            wait_state('ONLINE')
                            assert ai()=='READY'
                            print('Recovery while answering leaves no process PASS')
                            assert ai('ai-forget')=='EMPTY'
                            assert stored.read_bytes()==wifi_only
                            taps.write(bytes([2]))
                            time.sleep(.2)
                            assert (root/'touch-requests').read_bytes()==b'+'
                        assert wifi('forget')=='EMPTY'
                        print('Standalone AI, wrong setup code, reboot without a PIN, double tap guard and key removal PASS')
                        print('Old PIN profiles, cancel, resealed once, restart without a PIN PASS')
                        prior=marks.read_bytes()
                        voice(3,prior+b'+')
                        assert lab.request(host,'recovery',key=key)=='LAB RECOVERY'
                        assert restarted.wait(timeout=2)==0
                        assert marks.read_bytes()==prior+b'+-'
                        print('Recovery aborts active microphone PASS')
                    finally:
                        if restarted.poll() is None:restarted.kill()
            finally:
                if service.poll() is None:service.kill()
    finally:os.close(host);os.close(device)
print('Development service PTY lifecycle PASS')
