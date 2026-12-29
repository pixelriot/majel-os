"""M09 service test: local transcription. Independent test key, PTY, no device.

Covers model install over signed USB chunks, damaged and interrupted files,
LOCAL without Wi-Fi, key or clock, TEXT ONLY dictation, INTELLIGENCE OFF
(no recording for the model, local stopwatch instead), worker errors, late
output, cancel, timeout, AUTO only with INTELLIGENCE, LOCAL+OPENAI with one
model request and no audio, OPENAI+OPENAI with one transcription more,
SPOKEN only for real text answers, switching back to OPENAI and recovery
during a local run. Every network job of the service is counted: LOCAL with
INTELLIGENCE OFF must cause none.

  python3 tests/lab_local.py          host build of the service
  python3 tests/lab_local.py --arm    ARM64 service under QEMU
  python3 tests/lab_local.py --real   additionally the real engine and model
                                      (build/stt) with synthetic speech
"""
from pathlib import Path
import hashlib,io,contextlib,os,pty,random,subprocess as sp,sys,tempfile,time,tty
sys.path.insert(0,str(Path.cwd()))
import lab,wifi_join

REAL='--real' in sys.argv
FIXTURE=Path('tests/lab_net_fixture.py').resolve()

def manifest_inc(engine,model):
    e,m=engine.read_bytes(),model.read_bytes()
    return (f'#define STT_ENGINE_SIZE {len(e)}L\n#define STT_ENGINE_SHA256 "{hashlib.sha256(e).hexdigest()}"\n'
            f'#define STT_MODEL_SIZE {len(m)}L\n#define STT_MODEL_SHA256 "{hashlib.sha256(m).hexdigest()}"\n')

with tempfile.TemporaryDirectory() as work:
    root=Path(work)
    # Every call of the network worker is logged before the fixture runs.
    (root/'net-test').write_text(f'#!/bin/sh\necho "$*" >> net-calls\nexec {sys.executable} {FIXTURE} "$@"\n')
    (root/'net-test').chmod(0o755)
    src=root/'src';src.mkdir()
    if REAL:
        engine=Path('build/stt/majel-stt').resolve();model=Path('build/stt/ggml-base-q5_1.bin').resolve()
    else:
        engine=src/'engine';model=src/'model'
        engine.write_text(f'#!{sys.executable} -I\n'+Path('tests/stt_fixture.py').read_text())
        model.write_bytes(random.Random(9).randbytes(2_300_000))
    (root/'expected-model').write_text(hashlib.sha256(model.read_bytes()).hexdigest())
    (root/'stt-manifest.inc').write_text(manifest_inc(engine,model))
    fixture_manifest={'STT_ENGINE':(engine.stat().st_size,hashlib.sha256(engine.read_bytes()).hexdigest()),
                      'STT_MODEL':(model.stat().st_size,hashlib.sha256(model.read_bytes()).hexdigest())}
    files=((b'E',engine,'STT_ENGINE'),(b'M',model,'STT_MODEL'))
    key=lab.Ed25519PrivateKey.generate()
    (root/'lab-key.inc').write_text(','.join(map(str,key.public_key().public_bytes_raw())))
    binary=[str(root/'service')]
    if '--arm' in sys.argv:
        sp.run(['bash','wifi/build-screen.sh','--lab-test',root],check=True)
        binary=['qemu-aarch64-static','-L',str(Path('build/wpa').resolve()),str(Path('build/lab-test').resolve())]
    else:
        sp.run(['cc','-Wall','-Werror','-DLAB_TEST','-I'+work,'boot/lab.c','-lcrypto','-o',root/'service'],check=True)
    os.mkfifo(root/'touch-test')
    host,device=pty.openpty()
    tty.setraw(device)
    marks=root/'voice-test';screen=root/'screen-test'
    def m():return marks.read_bytes() if marks.exists() else b''
    def shown():return screen.read_text(encoding='latin-1').splitlines() if screen.exists() else []
    def calls():return (root/'net-calls').read_text().splitlines() if (root/'net-calls').exists() else []
    def locals_():return (root/'locals').read_bytes().count(b'+') if (root/'locals').exists() else 0
    def until(test,what,tries=100,step=.1):
        for _ in range(tries):
            if test():return
            time.sleep(step)
        raise AssertionError((what,shown()[-5:],m()))
    def tap(*codes):
        with (root/'touch-test').open('wb',buffering=0) as t:t.write(bytes(codes))
        time.sleep(.25)
    def control(name,value=None):
        p=root/name
        if value is None:p.unlink(missing_ok=True)
        else:p.write_text(value)
    service=None
    resident=[0]
    def mode_is(text):
        modes=[l for l in shown() if l.startswith('MODE ')]
        return bool(modes) and modes[-1]=='MODE '+text
    def kids():
        n=0
        for stat in Path('/proc').glob('[0-9]*/stat'):
            try:fields=stat.read_text().rsplit(')',1)[1].split()
            except OSError:continue
            if int(fields[1])==service.pid:n+=1
        return n
    def start():
        return sp.Popen(binary,stdin=device,cwd=root)
    def status(load=False):return lab.stt_status(host,load,key)
    try:
        service=start()
        assert lab.request(host,'status')=='READY'
        # 1. No storage, no model: OPENAI stays, LOCAL is refused, MAJEL works.
        assert status().startswith('MISSING runs=0'),status()
        until(lambda:'MODE 0 0' in shown(),'mode shown')
        tap(29)
        until(lambda:'ANSWER NO LOCAL MODEL / INSTALL VIA USB' in shown(),'no model')
        tap(5)
        until(lambda:'ANSWER TRANSCRIPTION NEEDS WIFI AND API KEY' in shown(),'offline openai')
        assert lab.storage(host,True,key)[0]
        print('No model: OPENAI kept, LOCAL refused, service usable PASS')
        # 2. Signed chunks only, pinned hash, range and offset checks.
        try:lab.stt_chunk(host,b'E',0,b'x',lab.Ed25519PrivateKey.generate())
        except RuntimeError as err:assert str(err)=='LAB DENIED'
        else:raise AssertionError('unsigned chunk')
        size=fixture_manifest['STT_ENGINE'][0]
        wrong=engine.read_bytes()[:-1]+b'#'
        for at in range(0,len(wrong),lab.STT_CHUNK):   # the real engine needs several chunks
            reply=lab.stt_chunk(host,b'E',at,wrong[at:at+lab.STT_CHUNK],key)
        assert reply==['ERROR','HASH','0'],reply
        stt=root/'tp-phone/stt'
        assert stt.stat().st_mode&0o777==0o700 and not list(stt.iterdir())
        assert lab.stt_chunk(host,b'M',fixture_manifest['STT_MODEL'][0],b'x',key)==['ERROR','RANGE','0']
        assert lab.stt_chunk(host,b'M',1000000,b'x',key)[:2]==['ERROR','OFFSET']
        assert lab.stt_chunk(host,b'X',0,b'x',key)==['ERROR','RANGE','0']
        first=model.read_bytes()[:lab.STT_CHUNK]
        assert lab.stt_chunk(host,b'M',0,first,key)==['PART',str(len(first))]
        assert lab.stt_chunk(host,b'M',0+5,b'y',key)==['ERROR','OFFSET',str(len(first))]
        assert not (stt/'model').exists() and (stt/'.model-new').stat().st_size==len(first)
        assert status().startswith('MISSING')
        print('Unsigned chunk, wrong hash, range, offset and interrupted upload PASS')
        # 3. Complete install. The verified files go to RAM, LOCAL becomes available.
        assert lab.stt_install(host,key,files,fixture_manifest)=='READY'
        assert not (stt/'.model-new').exists() and not (stt/'.engine-new').exists()
        for name,mode in (('engine',0o555),('model',0o444)):
            assert (stt/name).stat().st_mode&0o777==0o600
            assert (root/'run-stt'/name).stat().st_mode&0o777==mode
            assert (root/'run-stt'/name).read_bytes()==(engine if name=='engine' else model).read_bytes()
        assert (root/'run-stt').stat().st_mode&0o777==0o711
        assert status().startswith('READY')
        tap(29)
        until(lambda:'MODE 1 1' in shown(),'local selected')
        print('Signed install, pinned hash, RAM copy and LOCAL selectable PASS')
        # 4. Offline: no Wi-Fi profile, no key, no clock. TEXT ONLY dictation;
        # INTELLIGENCE starts OFF with a local model and records nothing for a model.
        # M11: choosing LOCAL leaves INTELLIGENCE as it was (OPENAI without a model).
        def intelligence():return [l for l in shown() if l.startswith('INTELLIGENCE ')][-1][13:]
        assert intelligence()=='OPENAI'
        tap(32);until(lambda:intelligence()=='OFF','intelligence off')
        seen=len(shown())
        def local(text,taps=(38,),expect=None):
            until(lambda:kids()<=resident[0],'idle')
            offset=len(shown())
            control('stt-say',text)
            (root/'finish-clip').touch()
            tap(*taps)
            if expect and REAL:until(lambda:any(expect in line for line in shown()[offset:]),expect,tries=3000)
            elif expect:until(lambda:expect in shown()[offset:],expect)
        def work():
            lines=[l for l in shown() if l.startswith('WORKSPACE ')]
            return lines[-1][10:].rsplit(' ',1)[0] if lines else None
        if not REAL:
            local('Grüße aus Köln',(38,),'LOCAL GR\xdc\xdfE AUS K\xd6LN')
            assert m().endswith(b't') and locals_()==1
            local('Zeig mir den RAM.',(5,),'LOCAL ZEIG MIR DEN RAM.')
            assert locals_()==2
            # ASK with INTELLIGENCE OFF: no recording, the local stopwatch instead.
            before=m()
            tap(7)
            until(lambda:shown()[-1]=='NOTE INTELLIGENCE OFF / USE KEYS','off offers the stopwatch')
            assert work()=='S1 stopwatch balanced green empty' and b'+' not in m()[len(before):]
            (root/'finish-clip').unlink(missing_ok=True)
            tap(33);until(lambda:work()=='S1 stopwatch balanced green running','start key offline')
            tap(34);until(lambda:work()=='S1 stopwatch balanced green paused','pause key offline')
            tap(35);until(lambda:work()=='S1 stopwatch balanced green running','resume key offline')
            tap(31);until(lambda:work()=='S1 - balanced green running','home keeps the watch offline')
            tap(37);until(lambda:work()=='S1 stopwatch balanced green running','desktop time offline')
            assert locals_()==2 and not calls()
            # AUTO needs INTELLIGENCE: nothing listens. Teaching again is local,
            # sends nothing and ends on the settings page with the microphone off.
            tap(23);until(lambda:shown()[-1]=='NOTE AUTO NEEDS INTELLIGENCE','auto refused')
            tap(26);time.sleep(.3)
            assert m()[len(before):].count(b'l')==1 and (root/'panel-test').read_text().splitlines()[-1]=='PAGE 8'
            tap(43);tap(40)
            assert not m()[len(before):].count(b'W') and not m()[len(before):].count(b'L')
            print('Offline LOCAL: TEXT ONLY with umlauts, OFF records nothing, stopwatch keys without network, AUTO refused PASS')
            # 5. Worker errors, late output, cancel, timeout. Nothing late is shown.
            for mode,message in (('empty','ANSWER NO SPEECH RECOGNIZED'),('fail23','ANSWER LOCAL MODEL UNUSABLE'),
                                 ('garbage','ANSWER LOCAL TRANSCRIPTION FAILED'),('crash','ANSWER LOCAL TRANSCRIPTION FAILED'),
                                 ('error-exit','ANSWER LOCAL TRANSCRIPTION FAILED')):
                control('stt-mode',mode)
                local('Zeig mir die CPU',(38,),message)
                assert 'LOCAL ZEIG MIR DIE CPU' not in shown(),mode
            control('stt-mode','late')
            local('Zeig mir die CPU',(38,))
            until(lambda:(root/'stt-waiting').exists(),'late worker')
            tap(6)
            until(lambda:'ANSWER TRANSCRIPTION CANCELLED' in shown(),'cancel')
            until(lambda:kids()==0,'worker gone')
            (root/'stt-waiting').unlink()
            seen=len(shown())
            local('Zeig mir die CPU',(38,))
            until(lambda:(root/'stt-waiting').exists(),'local worker before Home')
            tap(31)
            until(lambda:'SHELL HOME' in shown()[seen:],'Home during local transcription')
            until(lambda:kids()==0,'no local worker after Home')
            (root/'stt-waiting').unlink()
            assert shown()[-2]=='SHELL HOME' and 'LOCAL ZEIG MIR DIE CPU' not in shown()
            assert work()=='S1 - balanced green running'
            print('Home cancels delayed local transcription PASS')
            control('short-limit','')
            local('Zeig mir die CPU',(38,))
            until(lambda:'ANSWER NO RESPONSE IN TIME' in shown(),'timeout')
            until(lambda:kids()==0,'worker gone after timeout')
            control('short-limit');control('stt-mode')
            (root/'stt-waiting').unlink(missing_ok=True)
            time.sleep(.5)
            assert 'LOCAL ZEIG MIR DIE CPU' not in shown()
            local('Zeig mir die CPU',(38,),'LOCAL ZEIG MIR DIE CPU')
            assert work()=='S1 - balanced green running'
            print('Empty, model error, invalid text, crash, error exit, late output, cancel, timeout; stopwatch untouched PASS')
            # Back during the recording: no clip, no worker, nothing shown.
            n=locals_()
            control('stt-say','Nur ein Test')
            tap(38);until(lambda:m().endswith(b'+'),'recording')
            tap(4);until(lambda:m().endswith(b'+-') or m().endswith(b'+.'),'recording ended')
            time.sleep(1)
            assert locals_()==n and kids()<=resident[0] and 'LOCAL NUR EIN TEST' not in shown()
            local('Jetzt aber.',(38,),'LOCAL JETZT ABER.')
            print('Back while recording starts no worker, next recording works PASS')
            assert not calls(),calls()
            assert not (root/'speeches').exists()
            print('Zero network jobs in LOCAL with INTELLIGENCE OFF PASS')
        else:
            # Real engine, synthetic voice (tests/stt_speech.py). The dictation
            # check is on words that every voice got right in tests/stt_engine.py.
            sentences={'ram-thorsten-medium':('',(38,),'LOCAL '),
                       'dictation-kerstin-low':('',(38,),'SCH\xd6N UND DIE STRA\xdfE IST'),
                       'question-thorsten-high':('',(38,),'LOCAL WIE SP\xc4T IST')}
            control('slow-engine','')
            for name,(text,taps,expect) in sentences.items():
                (root/'clip.wav').write_bytes(Path(f'build/stt/speech/{name}.wav').read_bytes())
                t=time.monotonic()
                local(text,taps,expect)
                print(f'  real engine {name}: {time.monotonic()-t:.1f} s (QEMU)')
            print('Status:',status())
            assert not calls()
            print('Real engine in the service: TEXT ONLY dictation with umlauts, no network PASS')
        # 7. Interrupted update keeps the last valid file. Damaged file after restart.
        assert lab.stt_chunk(host,b'M',0,b'z'*1000,key)==['PART','1000']
        assert hashlib.sha256((stt/'model').read_bytes()).hexdigest()==fixture_manifest['STT_MODEL'][1]
        assert lab.request(host,'recovery',key=key)=='LAB RECOVERY'
        assert service.wait(timeout=5)==0
        (root/'run-stt/engine').unlink();(root/'run-stt/model').unlink()
        service=start()
        assert lab.request(host,'status')=='READY'
        assert status().startswith('READY')
        until(lambda:mode_is('1 1'),'local default after restart')
        assert lab.request(host,'recovery',key=key)=='LAB RECOVERY'
        assert service.wait(timeout=5)==0
        (root/'run-stt/engine').unlink();(root/'run-stt/model').unlink()
        data=bytearray((stt/'model').read_bytes());data[1234]^=1
        (stt/'model').write_bytes(bytes(data))
        service=start()
        assert lab.request(host,'status')=='READY' and status().startswith('DAMAGED')
        until(lambda:mode_is('1 2'),'damaged')
        tap(29)
        until(lambda:'ANSWER LOCAL MODEL DAMAGED / INSTALL AGAIN' in shown(),'damaged refused')
        assert lab.request(host,'status')=='READY'
        assert lab.stt_install(host,key,files[1:],fixture_manifest)=='READY'
        print('Interrupted update keeps last file, restart, damaged model refused, reinstall PASS')
        # 8. Back to OPENAI with Wi-Fi and key: cloud path unchanged, LOCAL again offline.
        tap(29)
        until(lambda:mode_is('1 1'),'local again')
        # Started with a damaged model: never OPENAI by itself.
        assert intelligence()=='OFF'
        creds=wifi_join.join_packet('abc','password')
        def wifi(action='status',payload=b''):return lab.profile(host,'wifi-'+action,payload,key)
        def wait_state(state):
            until(lambda:wifi()==state,state)
        assert wifi('setup',lab.seal(creds,'0123'))=='LOCKED'
        pin=[20,10,11,12,21]
        tap(*pin);wait_state('ONLINE')
        def ai(mode='ai-status',payload=b''):return lab.assistant(host,mode,payload,key)
        assert ai('ai-setup',lab.seal_assistant('sk-fixtureonly',lab.OPEN_PIN,ai('clock')))=='PENDING'
        wait_state('ONLINE')
        assert ai()=='READY'
        resident[0]=1
        n=len(calls())
        tap(2)  # Even a stale ASK COMPUTER tap must not start a cloud job in LOCAL.
        time.sleep(.3)
        assert len(calls())==n and kids()==resident[0]
        def real_clip(name):
            if REAL:(root/'clip.wav').write_bytes(Path(f'build/stt/speech/{name}.wav').read_bytes())
        # LOCAL + OFF while online: still no network job, no recording for a model.
        tap(7)
        until(lambda:shown()[-1]=='NOTE INTELLIGENCE OFF / USE KEYS','off while online')
        real_clip('dictation-kerstin-low')
        local('Nur ein Diktat',(38,),'LOCAL ' if REAL else 'LOCAL NUR EIN DIKTAT')
        assert len(calls())==n,'LOCAL used the network while online'
        def questions():return (root/'questions').read_text().splitlines() if (root/'questions').exists() else []
        def states():return (root/'states').read_text().splitlines() if (root/'states').exists() else []
        if not REAL:
            # LOCAL + OPENAI: the local text goes to the model, exactly one request, no audio.
            tap(32);until(lambda:shown()[-1]=='INTELLIGENCE OPENAI','intelligence on')
            k=len(calls())
            local('Wie geht es dir?',(7,),'ASKING WIE GEHT ES DIR?')
            until(lambda:shown()[-1].startswith('QA '),'cloud answer for a local text')
            assert calls()[k:]==[''] and questions()==['Wie geht es dir?'],calls()[k:]
            # The restart in step 7 emptied the stopwatch: it lives in RAM only.
            assert (root/'contexts').read_text().strip()=='-' and states()[-1]=='S1 stopwatch balanced green empty'
            control('answer-call','stopwatch start')
            local('Starte die Stoppuhr.',(7,))
            until(lambda:work()=='S1 stopwatch balanced green running','call after local text')
            assert calls()[k:]==['',''] and len(questions())==2
            control('answer-call')
            print('LOCAL+OPENAI: one model request per spoken command, no audio upload, tool call PASS')
            # SPOKEN counts only for a real text answer, in AUTO as in ACTIVE.
            tap(25);until(lambda:m().endswith(b'S'),'spoken on')
            control('answer-call','stopwatch pause')
            local('Halt.',(7,))
            until(lambda:work()=='S1 stopwatch balanced green paused','call with SPOKEN')
            time.sleep(.6)
            assert not (root/'speeches').exists() and not any(l.startswith('SPEECH') for l in shown()[-3:])
            control('answer-call')
            local('Wie hoch ist der Kölner Dom?',(7,))
            until(lambda:any(l.startswith('SPEAK ') for l in shown()[-3:]),'spoken text answer')
            assert (root/'speeches').read_text().splitlines()==['Die Antwort 4.']
            tap(28);until(lambda:shown()[-1]=='SPEECH STOPPED','stop playback')
            assert sum(c.endswith(' tts') for c in calls()[k:])==1 and not any(c.endswith(' stt') for c in calls()[k:])
            print('SPOKEN only for a real text answer, not for a tool call PASS')
            # Switching off ends AUTO, closes the microphone, clears the context.
            tap(23);until(lambda:m().endswith(b'W'),'listen local+openai')
            tap(32)
            until(lambda:shown()[-1]=='INTELLIGENCE OFF' and m().endswith(b'w'),'off ends AUTO')
            tap(32);until(lambda:shown()[-1]=='INTELLIGENCE OPENAI','on again')
            local('Und jetzt?',(7,))
            until(lambda:len(questions())==5,'question after off and on')
            assert (root/'contexts').read_text().splitlines()[-1]=='-'
            # The SPOKEN preference survives switching off and on: the answer is read.
            until(lambda:'QA DIE ANTWORT 5' in shown()[-3:] and shown()[-1].startswith('SPEAK '),'answer after off and on')
            tap(28);until(lambda:shown()[-1]=='SPEECH STOPPED','stop playback again')
            tap(25);until(lambda:m().endswith(b's'),'text replies again')
            print('INTELLIGENCE OFF ends AUTO and forgets the conversation PASS')
        # M11: neither direction of TRANSCRIPTION touches INTELLIGENCE.
        for value in ('OFF','OPENAI') if intelligence()=='OPENAI' else ('OPENAI','OFF'):
            tap(32);until(lambda:intelligence()==value,'intelligence '+value)
            lines=len([l for l in shown() if l.startswith('INTELLIGENCE ')])
            tap(30);until(lambda:mode_is('0 1'),'openai, intelligence '+value)
            tap(29);until(lambda:mode_is('1 1'),'local, intelligence '+value)
            assert len([l for l in shown() if l.startswith('INTELLIGENCE ')])==lines,value
        if intelligence()=='OPENAI':tap(32);until(lambda:intelligence()=='OFF','off')
        tap(30);until(lambda:mode_is('0 1'),'openai transcription')
        tap(29);until(lambda:mode_is('1 1'),'local selected again')
        assert intelligence()=='OFF'
        tap(30);until(lambda:mode_is('0 1'),'openai selected')
        if not REAL:
            # OPENAI transcription with INTELLIGENCE OFF: no recording on the mic key,
            # TEXT ONLY is one transcription and nothing else.
            (root/'clip.wav').unlink(missing_ok=True)   # the cloud fixture expects its own clip
            k=len(calls());q=len(questions())
            tap(7)
            until(lambda:shown()[-1]=='NOTE INTELLIGENCE OFF / USE KEYS','off with openai transcription')
            control('stt-say','Hallo Majel')
            (root/'finish-clip').touch()
            tap(38)
            until(lambda:m().endswith(b'T'),'TEXT ONLY over OpenAI')
            time.sleep(.4)
            assert len(calls())==k+1 and calls()[-1].endswith(' stt') and len(questions())==q
            # OPENAI + OPENAI: one transcription and one model request.
            tap(32);until(lambda:shown()[-1]=='INTELLIGENCE OPENAI','intelligence on for cloud')
            control('stt-say','Wie spät ist es in Tokio?')
            (root/'finish-clip').touch()
            tap(7)
            until(lambda:'ASKING WIE SP\xc4T IST ES IN TOKIO?' in shown(),'cloud question')
            until(lambda:shown()[-1].startswith('QA ') and kids()<=1,'cloud done')
            new_calls=calls()[k+1:]
            assert len(new_calls)==2 and new_calls[0].endswith(' stt') and new_calls[1]=='',new_calls
            # TEXT ONLY stays a one-shot without a model request, also with INTELLIGENCE on.
            control('stt-say','Hallo Majel')
            (root/'finish-clip').touch()
            tap(38)
            until(lambda:m().endswith(b'T'),'TEXT ONLY with intelligence on')
            time.sleep(.4)
            assert len(calls())==k+4 and calls()[-1].endswith(' stt') and len(questions())==q+1
            print('OPENAI+OPENAI: one transcription plus one model request; OFF and TEXT ONLY without model PASS')
        else:
            control('stt-say','Hallo Majel')
            (root/'clip.wav').unlink(missing_ok=True)
            (root/'finish-clip').touch()
            tap(38)
            until(lambda:m().endswith(b'T'),'cloud transcript')
            assert calls()[-1].endswith(' stt'),calls()[-1]
            print('OPENAI again: TEXT ONLY transcript over the cloud path PASS')
        # 9. Recovery during a local run leaves no process.
        tap(29);until(lambda:mode_is('1 1'),'local for recovery')
        if REAL:   # the real engine needs about 25 s under QEMU
            real_clip('cpu-thorsten-medium')
            local('',(38,))
            until(lambda:kids()>resident[0],'real worker running')
            time.sleep(2)
        else:
            control('stt-mode','late')
            local('Zeig mir die CPU',(38,))
            until(lambda:(root/'stt-waiting').exists(),'late before recovery')
        assert lab.request(host,'recovery',key=key)=='LAB RECOVERY'
        assert service.wait(timeout=5)==0
        time.sleep(.3)
        left=[p for p in Path('/proc').glob('[0-9]*/cmdline') if b'run-stt/model' in (p.read_bytes() if p.exists() else b'')]
        assert not left,left
        print('Recovery during a local run leaves no worker PASS')
    finally:
        if service and service.poll() is None:
            service.kill();service.wait()
print('M09 local transcription service PASS')
