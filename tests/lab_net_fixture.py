#!/usr/bin/env python3
"""No real network. Exercise the stream used between service and worker."""
import re
import sys
import time
if sys.argv[1:] and sys.argv[-1]=='stt':
    from pathlib import Path
    assert len(sys.argv)==3 and abs(int(sys.argv[1])-time.time())<10
    if Path('block-upload').exists():
        Path('blocked').touch()
        time.sleep(20)
        sys.exit(1)
    data=sys.stdin.buffer.read()
    assert data==b'sk-fixtureonly\nRIFF'+bytes(320040)
    with open('uploads','ab') as out:out.write(b'+')
    said=Path('stt-say').read_text() if Path('stt-say').exists() else 'Hallo Majel'
    if not said.strip():sys.exit(25)
    # Same display form as wifi/api.h: uppercase, umlauts, safe punctuation.
    shown=''.join(c if c=='ß' else c.upper() for c in said)
    shown=''.join(c if c.isascii() and (c.isalnum() or c in '+./%-,?!:') or c in 'ÄÖÜß' else ' ' for c in shown)
    print('AI HEARD '+' '.join(said.split()))
    print('AI TEXT '+' '.join(shown.split()))
    sys.exit(0)
if sys.argv[1:] and sys.argv[-1]=='tts':
    # M08: key, LF, the answer's original wording. Raw PCM on stdout.
    from pathlib import Path
    assert len(sys.argv)==3 and abs(int(sys.argv[1])-time.time())<10
    data=sys.stdin.buffer.read()
    key,text=data.split(b'\n',1)
    assert key==b'sk-fixtureonly' and text and b'\n' not in text
    with open('speeches','ab') as out:out.write(text+b'\n')
    mode=Path('tts-mode').read_text() if Path('tts-mode').exists() else 'ok'
    pcm=bytes([0x34,0x12])*24000
    if mode=='fail':sys.exit(24)
    if mode in ('wait','late'):
        # 'late': the audio is already in the pipe, the worker has not ended.
        if mode=='late':
            sys.stdout.buffer.write(pcm);sys.stdout.flush()
        Path('tts-waiting').touch()
        time.sleep(20)
        sys.exit(0)
    sys.stdout.buffer.write(pcm)
    sys.exit(0)
data=sys.stdin.buffer.read()
if re.fullmatch(rb'AUTO 616263 [0-9a-f]{64}',data):
    from pathlib import Path
    print('WIFI ONLINE',flush=True)
    for _ in range(1200):
        if Path('drop-wifi').exists():
            Path('drop-wifi').unlink()
            sys.exit(1)
        time.sleep(.1)
    sys.exit(1)
if re.fullmatch(rb'ASK2 [0-9]{10}\nsk-fixtureonly\nTell me one surprising fact about space in one short sentence\.',data):
    assert abs(int(data[5:15])-time.time())<10
    with open('touch-requests','ab') as out:out.write(b'+')
    time.sleep(.25)
    print('AI TEXT THE SUN IS A STAR')
    print('WIFI HTTP 200')
    sys.exit(0)
if re.fullmatch(rb'(LIVE [0-9]{10}|ASK2 [0-9]{10}\nsk-fixtureonly\nhello)',data):
    ai=data.startswith(b'ASK2')
    if ai:print('AI TEXT HELLO AGAIN')
    for line in ('REUSED','GATEWAY OK','DNS OK','TCP443 OK','TLS VERIFIED','HTTP 200' if ai else 'HTTP 401'):
        print('WIFI '+line)
    sys.exit(0)
# M10b: RS, the screen state record, GS, then the earlier turns and the
# question separated by US. Names only: no measured values.
spoken=re.fullmatch(rb'ASK2 ([0-9]{10})\nsk-fixtureonly\n\x1e(S1 [a-z_,-]+ [a-z_]+ [a-z]+ (?:empty|running|paused))\x1d([^\n\x1d\x1e]+)',data)
if spoken:
    from pathlib import Path
    assert abs(int(spoken[1])-time.time())<10
    with open('states','ab') as out:out.write(spoken[2]+b'\n')
    # Earlier turns precede the question, separated by US.
    *context,question=spoken[3].split(b'\x1f')
    question,*lookup=question.split(b'\x1c')
    if lookup:
        # M14: second round with the call record and the logbook result.
        assert len(lookup)==2 and lookup[0].startswith(b'logbook_search ')
        with open('lookups','ab') as out:out.write(b' | '.join(lookup)+b'\n')
        print('AI SAID Im Logbuch steht es.')
        print('AI TEXT IM LOGBUCH STEHT ES.')
        print('WIFI HTTP 200')
        sys.exit(0)
    assert len(context)%2==0 and len(context)<=12 and all(context)
    with open('questions','ab') as out:out.write(question+b'\n')
    with open('contexts','ab') as out:out.write(b' | '.join(context) or b'-');out.write(b'\n')
    # 'answer-call': the model chose one function; the client prints the
    # typed record exactly as wifi/api.h does, and nothing else.
    call=Path('answer-call').read_text() if Path('answer-call').exists() else None
    if Path('answer-wait').exists():
        Path('answer-waiting').touch()
        time.sleep(20)
        sys.exit(1)
    if Path('answer-late').exists():
        # The answer is already in the pipe, but the worker has not ended yet.
        # 'wait': it ends only after 20 s, 'fail': it exits with an error.
        reply=Path('answer-view').read_text() if Path('answer-view').exists() else 'LATE ANSWER'
        if call:print('AI CALL '+call,flush=True)
        else:
            print('AI SAID '+reply,flush=True)
            print('AI TEXT '+reply.upper(),flush=True)
        Path('answer-waiting').touch()
        if Path('answer-late').read_text()=='fail':sys.exit(1)
        time.sleep(20)
        print('WIFI HTTP 200')
        sys.exit(0)
    if Path('answer-error').exists():
        print('WIFI HTTP 429')
        sys.exit(1)
    if call:print('AI CALL '+call)
    elif Path('answer-view').exists():
        reply=Path('answer-view').read_text()
        print('AI SAID '+reply)
        print('AI TEXT '+reply)
    else:
        count=str(len(Path('questions').read_bytes().splitlines()))
        print('AI SAID Die Antwort '+count+'.')
        print('AI TEXT DIE ANTWORT '+count)
    print('WIFI HTTP 200')
    sys.exit(0)
print('WIFI START')
print('WIFI IFF_UP 1')
if data==b'SCAN':
    print('WIFI SCAN START 0')
    print('WIFI CELLS 3')
elif re.fullmatch(rb'ASK1 [0-9]{10} 616263 [0-9a-f]{64}\nsk-fixtureonly\nhello',data):
    print('AI TEXT HELLO GALAXY GRÜßE ÄÖÜ')
    for line in ('WPA2 OK','IPV4 OK','GATEWAY OK','DNS OK','TCP443 OK','TLS VERIFIED','HTTP 200'):
        print('WIFI '+line)
elif re.fullmatch(rb'HTPS [0-9]{10} 616263 [0-9a-f]{64}',data):
    for line in ('WPA2 OK','IPV4 OK','GATEWAY OK','DNS OK','TCP443 OK','TLS VERIFIED','HTTP 401'):
        print('WIFI '+line)
else:
    print('WIFI AUTH TIMEOUT')
    sys.exit(1)
print('WIFI IFF_DOWN 1')
