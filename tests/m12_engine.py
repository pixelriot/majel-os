"""M12: start, threads, measurements and questions back over the signed USB
path. PTY, own test key, stand-in workers of tests/stt_fixture.py, no device.

  python3 tests/m12_engine.py --arm [part ...]   ARM64 service under QEMU
Parts run at the same time, each with its own service and directory:
  start    with and without candidate, PIN and USB during the copy, low
           memory, damaged file, timeout, recovery while loading
  only     Parakeet installed without Whisper
  threads  2, 4, 6 and everything else, busy, restart, status fields that
           never mix two runs, the guided comparison of lab.py
  ask      a question back is text only, one model call, no action; cut and
           late turns do nothing
"""
from pathlib import Path
import csv,hashlib,io,multiprocessing,os,re,sys,tempfile,time,traceback
from contextlib import redirect_stdout
sys.path.insert(0,str(Path(__file__).resolve().parent))
import m11_engine
from m11_engine import FILES,KEY,Service,build,lab,wifi_join
import usb_link

PARTS=('start','only','threads','ask','keep')
PIN=(20,10,11,12,21)
PROFILE=lab.seal(wifi_join.join_packet('abc','password'),'0123')
online=lambda s:lab.profile(s.host,'wifi-status',b'',KEY)=='ONLINE'

def fields(s):return lab.stt_fields(s.status())
def raw(s,data,key=None):
    _,nonce=lab.challenge(s.host)
    usb_link.transmit(s.host,lab.package(key or KEY,nonce,b'Q',data))
    for line in lab.receive(s.host,time.monotonic()+10):
        if line.startswith((b'LAB STT ',b'LAB ERROR',b'LAB DENIED',b'LAB BUSY')):return line.decode()
def answers(s,text):return sum(l.startswith('ANSWER ') and text in l for l in s.lines())
def to_whisper(s,said):
    s.open_speech();s.tap(45);s.close_speech()
    assert s.field('engine')=='WHISPER'
    s.text_only(said,'LOCAL '+said.upper())
    assert s.engines()[-1]=='W'

def start(s):
    s.storage()
    f=fields(s)
    assert f['engine']=='WHISPER' and f['parakeet']=='MISSING' and f['threads_set']=='4'
    assert s.install('EM')=='READY'
    s.recovery();s.start()
    # Without a candidate Whisper Base stays selected and usable.
    assert s.field('engine')=='WHISPER' and s.mode().startswith('MODE 1 1')
    s.text_only('Eins','LOCAL EINS');assert s.engines()=='W'
    assert s.install('BN')=='INSTALLED' and s.field('engine')=='WHISPER'    # nothing changes while running
    assert lab.profile(s.host,'wifi-setup',PROFILE,KEY)=='LOCKED'
    s.tap(*PIN);s.until(lambda:online(s),'online',20)
    s.recovery();s.put('slow-load','');(s.root/'tp-phone/wifi.v1').write_bytes(PROFILE);s.start()
    # Selected and loading, INTELLIGENCE off, PIN dialog open and answered.
    seen=len(s.lines())
    f=fields(s);assert f['engine']=='PARAKEET' and f['parakeet']=='LOADING',f
    assert [l for l in s.lines() if l.startswith('INTELLIGENCE ')][-1:]!=['INTELLIGENCE OPENAI']
    slowest=0
    for _ in range(5):
        t=time.monotonic();assert lab.request(s.host,'status')=='READY';slowest=max(slowest,time.monotonic()-t)
    assert slowest<1,slowest
    s.tap(*PIN);s.until(lambda:online(s),'online while loading',20)
    assert s.field('parakeet')=='LOADING'
    runs=s.engines()
    s.text_only('Zwei','ANSWER PARAKEET IS LOADING / WAIT')
    assert s.engines()==runs and s.field('parakeet')=='LOADING'
    # Recovery while loading: nothing of the copy stays.
    s.recovery();assert not (s.root/'run-stt-b/model').exists()
    s.put('slow-load');s.start();s.until(lambda:online(s),'online',20)
    s.until(lambda:s.field('parakeet')=='READY','ready')
    assert s.engines()==runs                               # loading starts nothing
    s.text_only('Zwei','LOCAL ZWEI');assert s.engines()==runs+'B'
    # Each reason: named once, nothing sent, Whisper only by hand.
    model=s.root/'tp-phone/stt/model-b';good=model.read_bytes()
    bad=bytearray(good);bad[2_500_000]^=4
    calls=s.calls()
    for state,text in (('MEMORY','NOT ENOUGH MEMORY FOR PARAKEET. CHOOSE WHISPER'),('DAMAGED','PARAKEET FILES DAMAGED'),
                       ('TIMEOUT','PARAKEET LOADING TOOK TOO LONG')):
        s.recovery()
        (s.root/'screen-test').unlink()
        if state=='MEMORY':s.memory(1200)
        if state=='DAMAGED':model.write_bytes(bad)
        if state=='TIMEOUT':s.put('slow-load','');s.put('short-load','')
        s.start();s.until(lambda:online(s),'online',20)
        s.until(lambda:s.field('parakeet')==state,state)
        s.until(lambda:answers(s,text)==1,text)
        runs=s.engines();calls=s.calls()
        s.text_only('Drei','ANSWER LOCAL MODEL NOT READY')
        time.sleep(1)
        assert answers(s,text)==1 and s.engines()==runs and s.calls()==calls and s.mode().startswith('MODE 1 ')
        assert s.field('engine')=='PARAKEET' and not list((s.root/'run-stt-b').iterdir())
        to_whisper(s,'Vier')
        s.memory(3000);model.write_bytes(good);s.put('slow-load');s.put('short-load')
        s.parakeet();s.text_only('Fuenf','LOCAL FUENF');assert s.engines()==runs+'WB'
    print('Start with and without candidate, PIN and USB while loading, memory, damage, timeout, recovery, Whisper by hand PASS')

def only(s):
    s.storage();assert s.install('BN')=='INSTALLED'
    s.recovery();s.start()
    s.until(lambda:s.field('parakeet')=='READY','ready')
    assert s.status().startswith('MISSING') and s.field('engine')=='PARAKEET' and s.mode().startswith('MODE 1 ')
    s.text_only('Eins','LOCAL EINS');assert s.engines()=='B'
    print('Parakeet without Whisper is selected and usable PASS')

MEASURED=('clip_ms','trim_ms','pause_ms','start_ms','text_ms','show_ms')
def threads(s):
    s.ready()
    f=fields(s)
    assert f['lead']=='-1/-1/-1/-1/-1' and f['threads']=='-1' and all(f[k]=='-1' for k in MEASURED),f       # nothing measured yet
    # Exactly three signed values. Anything else changes nothing.
    for bad in (b'T',b'T0',b'T1',b'T3',b'T5',b'T8',b'T12',b'T44',b't4',b'2',b'T\x02',b'T-',b'T4 '):
        assert raw(s,bad)=='LAB ERROR',bad
    assert raw(s,b'T2',lab.Ed25519PrivateKey.generate())=='LAB DENIED'
    for bad in (0,1,3,8,'4'):
        try:lab.stt_threads(s.host,bad,KEY);raise AssertionError(bad)
        except RuntimeError as err:assert 'Erlaubt' in str(err)
    assert fields(s)['threads_set']=='4'
    s.parakeet()
    for n in (2,6,4):
        lab.stt_threads(s.host,n,KEY)
        before=int(s.field('runs'));s.text_only(f'Lauf {n}',f'LOCAL LAUF {n}')
        f=fields(s)
        assert f['threads']==f['threads_set']==str(n) and int(f['runs'])==before+1 and f['last']=='PARAKEET'
        assert int(f['clip_ms'])>0 and f['pause_ms']=='900' and 0<=int(f['start_ms'])<=int(f['text_ms'])<=int(f['show_ms'])
        assert f['load_ms']=='12' and f['infer_ms']=='345'
    assert (s.root/'threads').read_text()=='264'
    # Whisper always gets four, also while six are set for Parakeet.
    lab.stt_threads(s.host,6,KEY);to_whisper(s,'Weiss')
    f=fields(s);assert f['threads']=='4' and f['threads_set']=='6' and (s.root/'threads').read_text()=='2644'
    s.parakeet()
    # A refused recording leaves the last run whole, a cancelled one has no text time.
    s.text_only('Ganz','LOCAL GANZ');old=fields(s)
    s.memory(700);s.text_only('Nein','ANSWER NOT ENOUGH MEMORY FOR PARAKEET');s.memory(3000)
    now=fields(s)
    assert {k:v for k,v in now.items() if k!='avail_mib' and k!='temp'}=={k:v for k,v in old.items() if k!='avail_mib' and k!='temp'}
    s.put('stt-mode','late');s.text_only('Geheim');s.until((s.root/'stt-waiting').exists,'worker')
    # Between turns only: refused while a worker runs, the old value stays.
    assert raw(s,b'T2')=='LAB BUSY' and s.field('threads_set')=='6'
    s.tap(6);s.put('stt-mode');s.until(lambda:int(s.field('runs'))==int(old['runs'])+1,'cancelled run')
    f=fields(s);assert f['text_ms']==f['show_ms']=='-1' and int(f['clip_ms'])>0
    s.open_settings();s.tap(40)
    s.tap(38);s.until(lambda:s.lines('panel-test')[-1]=='RUN 1','recording')
    assert raw(s,b'T2')=='LAB BUSY';s.tap(4)
    # Longest possible line: a client drops anything over 512 bytes.
    line=s.status();wide=re.sub(r'=(-?\d+)(?=[ /]|$)',lambda m:'='+'9'*max(len(m[1]),7 if len(m[1])>1 else 6),line)
    wide=re.sub(r'lead=\S+','lead='+'/'.join(['99999']*5),wide)
    wide=re.sub(r'(engine|last)=\S+',r'\1=PARAKEET',wide).replace('READY','INSTALLED')
    assert len('LAB STT '+wide+'\r\n')<512,len(wide)
    assert not re.search('GANZ|GEHEIM|LAUF',line.upper())
    # Since 2.25 the value survives a restart.
    time.sleep(.8);s.recovery();s.start();assert fields(s)['threads_set']=='6'
    lab.stt_threads(s.host,4,KEY)
    s.until(lambda:s.field('parakeet')=='READY','ready');s.open_settings();s.tap(40)
    # The guided comparison with a person who answers: numbers only.
    order=[];asked=[0]
    def person(prompt):
        if 'j/n' in prompt:asked[0]+=1;return 'n' if asked[0]==2 else 'j'
        order.append(prompt.split('] ')[1][0])
        if len(order)==3:return ''                       # forgot to speak: repeated, not counted
        if len(order)==5:                                # Enter while the worker still runs
            s.put('stt-mode','slow');s.text_only('Mein Satz');s.until(lambda:raw(s,b'T4')=='LAB BUSY','busy');return ''
        s.put('stt-mode');s.text_only('Mein Satz','LOCAL MEIN SATZ');return ''
    out=s.root/'compare.csv';text=io.StringIO()
    with redirect_stdout(text):lab.stt_compare(s.host,out,KEY,person)
    rows=list(csv.DictReader(out.open()))
    assert len(order)==19 and len(rows)==18 and [r['threads'] for r in rows[::2]]==list('426264642') and order[2]==order[3]
    assert sum(r['richtig']=='n' for r in rows)==1 and 'SATZ' not in out.read_text().upper().split('\n',1)[1]
    assert 'Dieser' not in text.getvalue() and 'Kein einzelner neuer Lauf' in text.getvalue() and fields(s)['threads_set']=='4'
    seen=[]
    def lead(prompt):
        seen.append(prompt);s.text_only('Akku','LOCAL AKKU');return ''
    out=s.root/'lead.csv'
    with redirect_stdout(io.StringIO()):got=lab.stt_lead(s.host,out,KEY,lead)
    assert len(got)==len(seen)==6 and [g['art'] for g in got]==['warten','sofort']*3
    assert [got[0][k] for k in lab.LEAD_FIELDS]==[100,101,102,103,104] and 'LOCAL' not in out.read_text().upper()
    def stop(prompt):raise KeyboardInterrupt
    try:
        with redirect_stdout(io.StringIO()):lab.stt_compare(s.host,out,KEY,stop,((6,),))
    except KeyboardInterrupt:pass
    assert fields(s)['threads_set']=='4'                   # also after Ctrl+C
    print('Threads 2, 4, 6 signed and between turns only, Whisper unchanged, separate runs, guided comparison PASS')

def ask(s):
    s.ready();s.parakeet()
    assert lab.profile(s.host,'wifi-setup',PROFILE,KEY)=='LOCKED'
    s.tap(*PIN);s.until(lambda:online(s),'online',20)
    ai=lambda mode='ai-status',data=b'':lab.assistant(s.host,mode,data,KEY)
    assert ai('ai-setup',lab.seal_assistant('sk-fixtureonly',lab.OPEN_PIN,ai('clock')))=='PENDING'
    s.until(lambda:online(s) and ai()=='READY','key',20)
    s.tap(32);s.until(lambda:'INTELLIGENCE OPENAI' in s.lines(),'intelligence')
    count=lambda name:len(s.lines(name))
    def turn(said,expect):
        seen=len(s.lines());s.put('stt-say',said);(s.root/'finish-clip').touch();s.tap(7)
        s.until(lambda:any(expect in l for l in s.lines()[seen:]),expect);time.sleep(.5)
    work=lambda:[l for l in s.lines() if l.startswith('WORKSPACE ')][-1:]
    s.put('answer-call','stopwatch start');turn('Starte die Stoppuhr','WORKSPACE S1 stopwatch balanced green running')
    s.put('answer-call')
    before=work();q=count('questions')
    # Unclear or contradictory: the model asks back. Text, no action, one call.
    back='MEINST DU DIE STOPPUHR ODER DEN AKKU?'
    s.put('answer-view',back);turn('Mach das größer',back)
    time.sleep(1.5)
    assert count('questions')==q+1 and work()==before                       # no request by itself
    s.put('answer-view');turn('Den Akku','DIE ANTWORT')
    assert back in (s.root/'contexts').read_bytes().decode().splitlines()[-1] and count('questions')==q+2
    # A function name inside a question back stays text.
    s.put('answer-view','AI CALL STOPWATCH RESET');turn('Oder doch nicht','AI CALL STOPWATCH RESET')
    s.put('answer-view');assert work()==before
    # Cut by the time limit: no transcriber, no request, for LOCAL and OPENAI.
    q=count('questions');s.put('answer-call','stopwatch reset');s.put('clip-cut','')
    for tap,mode,local in ((30,'MODE 0 ',0),(29,'MODE 1 ',1)):
        s.tap(tap);s.until(lambda:s.mode().startswith(mode),mode)
        runs,calls=len(s.engines()),s.calls()
        turn('Setze die Stoppuhr zurück aber','NOT SENT TO AI')
        assert len(s.engines())==runs and s.calls()==calls
        seen=s.text_only('Nur Text');s.until(lambda:len(s.engines())+s.calls()==runs+calls+1,'text only')
        time.sleep(.5);assert (len(s.engines()),s.calls())==(runs+local,calls+1-local)
        s.tap(40)
    s.put('clip-cut')
    s.put('stt-mode','fail27');turn('Geheim','LOCAL TEXT INCOMPLETE');s.put('stt-mode')
    assert count('questions')==q and work()==before
    # Cancelled and late answers with a complete function call: no action.
    waiting=s.root/'answer-waiting'
    s.put('answer-late','wait');waiting.unlink(missing_ok=True)
    s.put('stt-say','Reset');(s.root/'finish-clip').touch();s.tap(7);s.until(waiting.exists,'question')
    s.tap(8);time.sleep(.5);assert work()==before
    s.put('answer-late','fail');waiting.unlink();s.put('stt-say','Reset');(s.root/'finish-clip').touch();s.tap(7)
    s.until(waiting.exists,'question');time.sleep(1);assert work()==before
    print('Question back: text, one call, state unchanged; cut, incomplete, cancelled and late turns do nothing PASS')
    # M14: logbook through restart and the second round of the real process.
    s.put('answer-late');s.until(lambda:s.calls()>=0 and not (s.root/'answer-late').exists(),'idle');time.sleep(.5)
    book=s.root/'tp-phone/logbook.v1';assert not book.exists()
    s.put('answer-call','logbook_add Reifen gewechselt, das Öl fehlt.')
    turn('Schreib ins Logbuch: Reifen gewechselt, das Öl fehlt','QA SAVED IN LOGBOOK: REIFEN GEWECHSELT, DAS ÖL FEHLT.')
    assert book.stat().st_mode&0o777==0o600 and b'Reifen' not in book.read_bytes()
    s.recovery();s.start();s.until(lambda:s.field('parakeet')=='READY','ready')
    s.until(lambda:online(s) and ai()=='READY','online',20)
    q=count('questions');s.put('answer-call','logbook_search all Reifen')
    turn('Wann habe ich die Reifen gewechselt','QA IM LOGBUCH STEHT ES.')
    found=(s.root/'lookups').read_text().splitlines()
    assert len(found)==1 and found[0].startswith('logbook_search all Reifen | 1 matching entries, 1 shown. [') and found[0].endswith('] Reifen gewechselt, das Öl fehlt.')
    assert count('questions')==q+1
    s.put('answer-call','logbook_undo');size=book.stat().st_size
    turn('Streich den letzten Eintrag','DELETE? ');assert book.stat().st_size==size
    seen=len(s.lines());s.tap(53);s.until(lambda:'ANSWER ENTRY DELETED' in s.lines()[seen:],'deleted');assert book.stat().st_size<size
    s.put('answer-call')
    print('Logbook: saved encrypted, found after a restart, one second round, deleted by the tap PASS')

def keep(s):
    """Settings across restarts of the real process."""
    s.ready()
    f=s.root/'tp-phone/settings.v1';time.sleep(.8)
    first=f.read_bytes();assert first[8]==0 and first[10]==1<<2|1<<4 and first[11]==0,first[:12]    # ready() taps LOCAL and OFF
    assert lab.profile(s.host,'wifi-setup',PROFILE,KEY)=='LOCKED'
    s.tap(*PIN);s.until(lambda:online(s),'online',20)
    s.parakeet();s.open_speech();s.tap(45);s.close_speech()      # Parakeet and back to Whisper
    lab.stt_threads(s.host,2,KEY)
    s.tap(29)                                               # still LOCAL
    s.tap(32) if [l for l in s.lines() if l.startswith('INTELLIGENCE ')][-1]=='INTELLIGENCE OFF' else None
    s.tap(26);s.tap(24)                                     # teach the word, stop
    time.sleep(1);assert f.exists() and f.stat().st_mode&0o7777==0o600 and f.stat().st_size==17348,f.stat()
    good=f.read_bytes();assert good[8]==1 and good[9]==2 and good[11]==1,good[:12]
    time.sleep(1.2);assert f.read_bytes()==good
    def again():
        before=s.calls()
        s.recovery();(s.root/'screen-test').unlink();(s.root/'panel-test').unlink()
        (s.root/'tp-phone/wifi.v1').write_bytes(PROFILE)        # an old profile: asks for its PIN
        s.start();time.sleep(.3)
        g=fields(s)
        # Behind the PIN dialog: what is shown, no request, no microphone.
        assert s.calls()==before and marks()==heard
        shown.update(route=s.mode()[:6],ai='INTELLIGENCE OPENAI' in s.lines(),auto='AUTO 1' in s.lines('panel-test'))
        return g['engine'],g['threads_set']
    shown={};sent=lambda:[l for l in s.lines('net-calls') if l]     # joining Wi-Fi has no arguments
    marks=lambda:sum((s.root/'voice-test').read_text().count(c) for c in 'WL+')
    on=dict(route='MODE 0',ai=True,auto=True);off=dict(route='MODE 1',ai=False,auto=False)
    # Own choices only: LOCAL and INTELLIGENCE were tapped, AUTO was stopped.
    assert good[10]==1<<2|2<<4,good[10]
    heard=marks();assert again()==('WHISPER','2') and f.read_bytes()==good
    assert shown==dict(route='MODE 1',ai=True,auto=False),shown
    s.tap(*PIN);s.until(lambda:online(s),'online',20);time.sleep(1);assert marks()==heard
    # OPENAI and AUTO chosen on the page. No key here, so nothing can listen.
    s.open_settings();s.tap(30);s.tap(44);s.tap(40);time.sleep(1)
    good=f.read_bytes();assert good[10]==2|2<<2|2<<4,good[10]
    assert again()==('WHISPER','2') and shown==on and f.read_bytes()==good
    s.tap(*PIN);s.until(lambda:online(s),'online',20);time.sleep(1);assert marks()==heard and not sent(),(marks(),heard,s.lines('net-calls'))
    # Everything switched off again is a choice as well.
    s.open_settings();s.tap(29);s.tap(32);s.tap(44);s.tap(40);time.sleep(1)
    assert f.read_bytes()[10]==1<<2|1<<4
    assert again()==('WHISPER','2') and shown==off
    f.write_bytes(good)
    # Damaged, cut, wrong rights, a link: defaults, named once, MAJEL works.
    text='SAVED SETTINGS DAMAGED. DEFAULTS ARE USED.'
    def broken(what):
        assert again()==('PARAKEET','4') and shown==off,(what,shown)
        s.tap(22);s.until(lambda:answers(s,text)==1,what)
        assert lab.request(s.host,'status')=='READY'
    bad=bytearray(good);bad[9000]^=1;f.write_bytes(bad);broken('damaged')
    f.write_bytes(good[:-1]);broken('cut')
    # Impossible choices with a valid checksum count as damaged.
    for flags in (3<<2,3<<4,64,255):
        bad=bytearray(good);bad[10]=flags;bad[-32:]=hashlib.sha256(bad[:-32]).digest();f.write_bytes(bad);broken(f'flags {flags}')
    # A file of 2.25: REPLIES only.
    bad=bytearray(good);bad[10]=1;bad[-32:]=hashlib.sha256(bad[:-32]).digest();f.write_bytes(bad)
    assert again()==('WHISPER','2') and shown==off
    f.write_bytes(good);f.chmod(0o644);broken('rights')
    f.unlink();other=s.root/'other';other.write_bytes(good);other.chmod(0o600);f.symlink_to(other);broken('link')
    # The next choice replaces it, also over a file left by a power cut.
    (s.root/'tp-phone/.settings-new').write_bytes(b'x');lab.stt_threads(s.host,6,KEY);time.sleep(1)
    assert not f.is_symlink() and f.read_bytes()[9]==6 and other.read_bytes()==good and not (s.root/'tp-phone/.settings-new').exists()
    assert again()==('PARAKEET','6')
    # Not writable: named once, the old file stays.
    old=f.read_bytes();(s.root/'tp-phone').chmod(0o500);n=len(s.lines())
    s.tap(22);lab.stt_threads(s.host,4,KEY);time.sleep(2)
    assert sum('SETTINGS NOT SAVED' in l for l in s.lines()[n:])==1
    (s.root/'tp-phone').chmod(0o700);assert f.read_bytes()==old
    # Whisper chosen but gone: Parakeet instead of nothing.
    f.unlink();f.write_bytes(good);f.chmod(0o600)
    for name in ('engine','model'):(s.root/'tp-phone/stt'/name).rename(s.root/('gone-'+name));(s.root/'run-stt'/name).unlink(missing_ok=True)
    assert again()==('PARAKEET','2') and not sent()
    # Recovery right after a change, sooner than the half second between two saves.
    for n in (6,4,2,6):
        lab.stt_threads(s.host,n,KEY);s.recovery();s.start();assert fields(s)['threads_set']==str(n),n
    print('All settings survive a restart, nothing listens or sends behind the PIN, damaged files mean defaults PASS')

def child(name,binary,queue):
    out=io.StringIO();ok=1;t=time.monotonic()
    with redirect_stdout(out),tempfile.TemporaryDirectory(prefix='m12-') as work:
        s=Service(binary,work)
        try:globals()[name](s)
        except BaseException:ok=0;out.write(traceback.format_exc()[-1800:])
        finally:s.end()
    queue.put((name,ok,out.getvalue(),time.monotonic()-t))

def main():
    names=[a for a in sys.argv[1:] if a in PARTS] or PARTS
    binary=build(Path('build/m12/engine'))
    context=multiprocessing.get_context('fork');queue=context.Queue()
    jobs=[context.Process(target=child,args=(n,binary,queue)) for n in names]
    for j in jobs:j.start()
    bad=0
    for _ in jobs:
        name,ok,out,took=queue.get(timeout=400)
        print(out,end='',flush=True)
        if not ok:bad=1;print(f'{name}: FAIL after {took:.0f} s')
    for j in jobs:j.join()
    if bad:sys.exit(1)
    print('M12 service PASS')
if __name__=='__main__':main()
