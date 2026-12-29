"""Offline Responses tests with a dummy key and a QEMU-based TLS stream fixture."""
import json,subprocess as sp
sp.run(['bash','wifi/build-screen.sh','--api-test'],check=True)
cmd=['qemu-aarch64-static','-L','build/wpa','-E','LD_LIBRARY_PATH=build/api/usr/lib','build/api-test']

def exchange(body,expected,status=200,chunked=True):
    if chunked:
        pieces=[body[i:i+17] for i in range(0,len(body),17)]
        wire=b'Transfer-Encoding: chunked\r\n\r\n'+b''.join(b'%x\r\n'%len(p)+p+b'\r\n' for p in pieces)+b'0\r\n\r\n'
    else:
        wire=b'Content-Length: %d\r\n\r\n'%len(body)+body
    res=sp.run(cmd,input=b'HTTP/1.1 %d Test\r\n'%status+wire,capture_output=True,timeout=5)
    assert res.returncode==expected,(res.returncode,res.stderr[:90])
    headers,raw=res.stderr.split(b'\r\n\r\n')
    assert b'Authorization: Bearer sk-fixtureonly\r\n' in headers
    assert b'Content-Length: %d'%len(raw) in headers
    obj=json.loads(raw)
    assert obj['input']=='Say "hi" in English' and not obj['store'] and obj['max_output_tokens']==80
    assert obj['instructions'].startswith('Answer in the language of the question')
    assert b'sk-fixtureonly' not in raw+res.stdout
    if expected:assert not res.stdout
    return res.stdout
good=json.dumps(dict(status='completed',output=[dict(type='reasoning'),dict(type='message',
    content=[dict(type='output_text',text='Hello, Galaxy!\nEXIT\nLISTEN')])])).encode()
for chunks in (True,False):
    assert exchange(good,0,chunked=chunks)==b'AI TEXT HELLO, GALAXY! EXIT LISTEN\n'
for code,expected in [(401,21),(403,22),(404,23),(429,24),(500,19),(302,19)]:
    exchange(b'{}',expected,code)
exchange(good.replace(b'completed',b'incomplete'),25)
exchange(b'{',25)
exchange(b'x'*65537,18,chunked=False)
print('ARM64 Responses client, JSON, HTTP status, chunking and text-only rendering PASS')

for escaped in (False,True):
    for text,expected in [('ÄÖÜ äöü ß ẞ','ÄÖÜ ÄÖÜ ß ß'),('A\u0308 o\u0308 u\u0308','Ä Ö Ü'),
                          ('Grüße aus Köln','GRÜßE AUS KÖLN'),('ü'*151,'Ü'*150)]:
        body=json.dumps(dict(status='completed',output=[dict(type='message',content=[
            dict(type='output_text',text=text)])]),ensure_ascii=escaped).encode()
        assert exchange(body,0)==('AI TEXT '+expected+'\n').encode()
print('German glyphs, UTF-8, JSON escapes and 150-cell bound PASS')

# Spoken questions: RS marks them, then the screen state and GS, then the
# earlier turns separated by US. Only they get the tools and the state as a
# separate developer message, and the original wording of the answer.
STATE='S1 - balanced green empty'
def respond(output,status='completed'):
    return json.dumps(dict(status=status,output=output)).encode()
def text_out(text):return [dict(type='message',content=[dict(type='output_text',text=text)])]
def call_out(name,args,raw=None,**extra):
    item=dict(type='function_call',call_id='call_1',name=name,arguments=raw if raw is not None else json.dumps(args))
    item.update(extra);return [dict(type='reasoning')]+[item]
def ask(payload,text='Weil kurzes Licht stärker streut.',expected=0,body=None,chunked=False):
    body=body or respond(text_out(text))
    if chunked:
        pieces=[body[i:i+17] for i in range(0,len(body),17)]
        wire=b'HTTP/1.1 200 Test\r\nTransfer-Encoding: chunked\r\n\r\n'+b''.join(b'%x\r\n'%len(p)+p+b'\r\n' for p in pieces)+b'0\r\n\r\n'
    else:wire=b'HTTP/1.1 200 Test\r\nContent-Length: %d\r\n\r\n'%len(body)+body
    res=sp.run(cmd+['ask',payload],input=wire,capture_output=True,timeout=5)
    assert res.returncode==expected,(res.returncode,payload[:40],res.stdout)
    if expected:
        assert not res.stdout
        if expected==26:assert not res.stderr
        return None,None
    raw=res.stderr.split(b'\r\n\r\n')[1]
    return json.loads(raw),res.stdout.decode()
def spoken(*turns,state=STATE):return '\x1e'+state+'\x1d'+'\x1f'.join(turns)
obj,out=ask(spoken('Warum ist der Himmel blau?'))
assert obj['input']==[{'role':'developer','content':'Screen now: nothing, top to bottom; layout balanced; colour green. Stopwatch: empty.'},
                      {'role':'user','content':'Warum ist der Himmel blau?'}],obj['input']
assert 'VIEW' not in obj['instructions'] and 'follow-up' in obj['instructions'] and 'exactly one function' in obj['instructions']
assert obj['parallel_tool_calls'] is False and obj['tool_choice']=='auto' and obj['max_output_tokens']==300
tools={t['name']:t for t in obj['tools']}
assert list(tools)==['stopwatch','display','logbook_add','logbook_search','logbook_undo'] and all(t['type']=='function' and t['strict'] for t in tools.values())
assert tools['stopwatch']['parameters']=={'type':'object','properties':{'action':{'type':'string',
    'enum':['start','pause','resume','reset','show'],'description':'What to do with the stopwatch.'}},
    'required':['action'],'additionalProperties':False}
items=tools['display']['parameters']['properties']['items']
assert items['type']=='array' and items['items']['enum']==['stopwatch','battery','ram','cpu'] and (items['minItems'],items['maxItems'])==(1,3)
assert tools['display']['parameters']['properties']['color']['enum'][-1]=='keep' and tools['display']['parameters']['required']==['items','layout','color']
assert out=='AI SAID Weil kurzes Licht stärker streut.\nAI TEXT WEIL KURZES LICHT STÄRKER STREUT.\n',out
turns=['Starte eine Stoppuhr','Done: stopwatch start.','Wie hoch ist der Kölner Dom?','Er ist 157 Meter hoch.','Und darunter den Akku']
obj,out=ask(spoken(*turns,state='S1 stopwatch,battery focus_first orange running'),body=respond(call_out('display',
    {'items':['stopwatch','battery'],'layout':'balanced','color':'keep'})))
assert obj['input'][:4]==[{'role':'assistant' if i&1 else 'user','content':t} for i,t in enumerate(turns[:4])]
assert obj['input'][4]['role']=='developer' and obj['input'][4]['content']==('Screen now: stopwatch, battery, top to bottom; '
    'layout focus_first; colour orange. Stopwatch: running.') and obj['input'][5]=={'role':'user','content':turns[4]}
assert out=='AI CALL display stopwatch,battery balanced keep\n',out
# A model text that looks like the old view command has no special rights.
assert ask(spoken('Zeig mir den RAM'),'VIEW CPU RAM')[1]=='AI SAID VIEW CPU RAM\nAI TEXT VIEW CPU RAM\n'
for bad in ['\x1e','\x1eA\x1fB','\x1e'+STATE,'\x1e'+STATE+'\x1d','\x1e'+STATE+'\x1dA\x1fB','\x1e'+STATE+'\x1dA\x1f\x1fB',
            spoken(*'ABCDEFGHIJKLMNO'),'\x1e'+STATE+'\x1dA\x1fB\x1e\x1fC',spoken('x'*513),'Frage\x1fmit Trenner','x'*513,
            '\x1eS1 RAM balanced green empty\x1dHallo','\x1eS1 - balanced keep empty\x1dHallo','\x1eHallo',
            '\x1eS1 - balanced green empty extra\x1dHallo',spoken('A\x1dB'),'Text mit \x1d Trenner']:
    ask(bad,expected=26)
obj,out=ask(spoken(*['ä'*256]*5,state='S1 stopwatch,battery,ram focus_first purple paused'))
assert len(obj['input'])==6
obj,out=ask('Normale Frage')
assert obj['input']=='Normale Frage' and 'tools' not in obj and 'parallel_tool_calls' not in obj and out.startswith('AI TEXT ')
print('Spoken questions with state context, function tools from the catalog, follow-ups, text without rights PASS')

# Function calls: exactly one valid call, otherwise nothing at all.
good_calls=[('stopwatch',{'action':'start'},'AI CALL stopwatch start\n'),
            ('stopwatch',{'action':'show'},'AI CALL stopwatch show\n'),
            ('display',{'color':'orange','layout':'focus_first','items':['stopwatch']},'AI CALL display stopwatch focus_first orange\n'),
            ('display',{'items':['cpu','ram','battery'],'layout':'balanced','color':'keep'},'AI CALL display cpu,ram,battery balanced keep\n')]
for name,args,line in good_calls:
    for chunked in (False,True):
        assert ask(spoken('Bitte'),body=respond(call_out(name,args)),chunked=chunked)[1]==line
assert ask(spoken('Bitte'),body=respond(call_out('stopwatch',None,raw=' { "action" : "pause" } ',status='completed')))[1]=='AI CALL stopwatch pause\n'
d=lambda **k:dict(dict(items=['stopwatch'],layout='balanced',color='keep'),**k)
rejected=[
    respond(call_out('timer',{'action':'start'})),                                       # unknown tool
    respond(call_out('stopwatch',{'action':'stop'})),                                    # value not allowed
    respond(call_out('stopwatch',{'action':'START'})),
    respond(call_out('stopwatch',{'action':'start','extra':1})),                         # extra field
    respond(call_out('stopwatch',{})),                                                   # missing field
    respond(call_out('stopwatch',None,raw='{"action":"start","action":"reset"}')),       # duplicate field
    respond(call_out('stopwatch',None,raw='{"action":"start","\\u0061ction":"reset"}')), # escaped duplicate
    respond(call_out('stopwatch',None,raw='{"action":"sta\\u0072t"}')),                  # escapes never needed
    respond(call_out('stopwatch',{'action':['start']})),                                 # wrong type
    respond(call_out('stopwatch',{'action':1})),
    respond(call_out('stopwatch',None,raw='{"action":"start"')),                         # incomplete JSON
    respond(call_out('stopwatch',None,raw='{"action":"start"} x')),
    respond(call_out('stopwatch',None,raw='["start"]')),
    respond(call_out('stopwatch',None,raw='{"action":"start"}'+' '*600)),                # oversized arguments
    respond(call_out('stopwatch',{'action':'start'},status='in_progress')),
    respond(call_out('stopwatch\u0000x',{'action':'start'})),
    respond(call_out('stopwatch',None,raw='{"action":"start\\u0000"}')),
    respond(call_out('display',d(items=[]))),
    respond(call_out('display',d(items=['stopwatch','battery','ram','cpu']))),
    respond(call_out('display',d(items=['ram','ram']))),
    respond(call_out('display',d(items=['disk']))),
    respond(call_out('display',d(items='ram'))),
    respond(call_out('display',d(layout='grid'))),
    respond(call_out('display',d(color='grey'))),
    respond(call_out('display',d(x=1,y=2))),                                             # no free coordinates
    respond(call_out('display',{'items':['ram'],'layout':'balanced'})),
    respond(call_out('stopwatch',{'action':'start'})+call_out('stopwatch',{'action':'pause'})[1:]),  # two calls
    respond(call_out('stopwatch',{'action':'start'})+text_out('Ich starte sie.')),        # text and call
    respond(text_out('Ich starte sie.')+call_out('stopwatch',{'action':'start'})),
    respond(call_out('stopwatch',{'action':'start'}),status='incomplete'),               # token budget hit
    respond([]),
    b'{"status":"completed","output":[{"type":"function_call","name":"stopwatch","arguments":"{\\"act',
]
single=respond(call_out('stopwatch',{'action':'start'}))
rejected.extend([
    single+b'{}',single+bytes([0])+b'ignored',
    single.replace(b'"name":',b'"name":"other","name":'),
    single.replace(b'"completed"',b'"completed'+bytes([92])+b'u0000extra"'),
    respond(call_out('stopwatch',{'action':'start'})+[dict(type='message',content=[dict(type='refusal')])]),
    respond([dict(type='unknown')]+call_out('stopwatch',{'action':'start'})),
])
for body in rejected:ask(spoken('Bitte'),expected=25,body=body)
# Plain USB questions never get tools and never run a call.
res=sp.run(cmd+['ask','Normale Frage'],input=b'HTTP/1.1 200 Test\r\nContent-Length: %d\r\n\r\n'%len(respond(call_out('stopwatch',{'action':'start'})))+
           respond(call_out('stopwatch',{'action':'start'})),capture_output=True,timeout=5)
assert res.returncode==25 and not res.stdout
print('Function calls: one valid call as a typed record; unknown, extra, duplicate, wrong type, mixed, double, incomplete rejected PASS')

# Exercise the exact freestanding converter and binary client handoff.
import io,math,struct,wave
from email.parser import BytesParser
from email.policy import default
def wav(pcm,mode='wav'):
    raw=sp.run(cmd+[mode],input=pcm,capture_output=True,check=True,timeout=8).stdout
    with wave.open(io.BytesIO(raw)) as stream:
        assert (stream.getframerate(),stream.getnchannels(),stream.getsampwidth())==(16000,1,2)
        assert stream.getnframes()==(len(pcm)//4+2)//3
    return raw
assert wav(struct.pack('<hh',2000,-1000)*7)[44:]==struct.pack('<h',500)*3
def tone(f):
    pattern=b''.join(struct.pack('<hh',*([round(12000*math.sin(2*math.pi*f*i/48000))]*2)) for i in range(48))
    return max(abs(v[0]) for v in struct.iter_unpack('<h',wav(pattern*100)[108:-64]))
assert tone(1000)>11000 and tone(12000)<100
raw=wav(struct.pack('<hh',1000,-1000)*480000)
assert len(raw)==320044 and not any(raw[44:])
print('WAV16 stereo mix, filtering, duration and size limits PASS')
def level(amplitude,f=1000):
    pattern=b''.join(struct.pack('<hh',*([round(amplitude*math.sin(2*math.pi*f*i/48000))]*2)) for i in range(48))
    out=wav(pattern*100,'wavn')
    assert out[:44]==wav(pattern*100)[:44]
    return max(abs(v[0]) for v in struct.iter_unpack('<h',out[44:]))
assert 22900<=level(2000)<=23200 and 22900<=level(6000)<=23200 and level(1200)==16*1204
assert level(28000)==max(abs(v[0]) for v in struct.iter_unpack('<h',wav(b''.join(struct.pack('<hh',*([round(28000*math.sin(2*math.pi*i/48))]*2)) for i in range(48))*100)[44:]))
assert 400<=level(30)<=520
assert not any(wav(bytes(4800),'wavn')[44:])
print('Quiet speech normalized to -3 dBFS, at most 24 dB, loud audio unchanged PASS')

def stt(payload,body,status=200,expected=0):
    wire=f'HTTP/1.1 {status} Test\r\nContent-Length: {len(body.encode())}\r\n\r\n'+body
    result=sp.run(cmd+[wire],input=b'sk-fixtureonly\n'+payload,capture_output=True,timeout=10)
    assert result.returncode==expected,(result.returncode,expected)
    if expected==26:assert not result.stderr
    else:
        request,rest=result.stderr.split(b'\r\n',1)
        assert request==b'POST /v1/audio/transcriptions HTTP/1.1'
        msg=BytesParser(policy=default).parsebytes(rest)
        assert msg['Authorization']=='Bearer sk-fixtureonly'
        assert int(msg['Content-Length'])==len(rest.split(b'\r\n\r\n',1)[1])
        fields={part.get_param('name',header='content-disposition'):part for part in msg.iter_parts()}
        assert fields['model'].get_payload(decode=True)==b'gpt-transcribe'
        assert fields['file'].get_filename()=='voice.wav'
        assert fields['file'].get_content_type()=='audio/wav'
        assert fields['file'].get_payload(decode=True)==payload
    if expected:assert not result.stdout
    return result.stdout
assert stt(raw,json.dumps({'text':'Grüße aus Köln!'}))=='AI HEARD Grüße aus Köln!\nAI TEXT GRÜßE AUS KÖLN!\n'.encode()
small=wav(bytes(4800))
for invalid in (b'',small[:-2],small+b'x',raw+b'xx',bytes(44)):
    stt(invalid,'{}',expected=26)
for code,expected in [(401,21),(403,22),(404,23),(429,24),(500,19),(302,19)]:
    stt(small,'{}',code,expected)
for body in ('{"text":""}','{"text":false}','{'):
    stt(small,body,expected=25)
print('Multipart WAV, short writes, fragmented transcript and errors PASS')
# The original wording keeps case and punctuation but never a control
# character, a line break or invalid UTF-8. It is cut at 400 bytes.
for text,heard in [('Warum ist der Himmel blau?','Warum ist der Himmel blau?'),
                   ('  Hallo\nAI TEXT X\r\t Majel  ','Hallo AI TEXT X Majel'),
                   ('Zeig\u0000 mir','Zeig'),('mir \u007f den RAM','mir den RAM'),
                   ('x'+'€'*200,'x'+'€'*133),('a'*399+'ü','a'*399),('Ä"\\','Ä"\\')]:
    out=stt(small,json.dumps({'text':text}))
    lines=out.decode().split('\n')
    assert lines[0]=='AI HEARD '+heard and lines[1].startswith('AI TEXT ') and lines[2:]==[''],out
body=b'{"text":"ok \xff\xfe\xc0\xaf\xed\xa0\x80\xf4\x90\x80\x80 ja \xc3\xa4"}'
wire=b'HTTP/1.1 200 Test\r\nContent-Length: %d\r\n\r\n'%len(body)+body
res=sp.run(cmd+[wire],input=b'sk-fixtureonly\n'+small,capture_output=True,timeout=10)
assert res.returncode==0 and res.stdout.split(b'\n')[0]=='AI HEARD ok ja ä'.encode(),res.stdout
print('Original transcript wording, control characters and byte limit PASS')

# M08 speech synthesis, offline. The reply text goes out as JSON, the PCM
# comes back on stdout unchanged, including NUL bytes, in fragmented reads.
def tts(text,body,status=200,expected=0,chunked=False):
    if chunked:
        pieces=[body[i:i+4093] for i in range(0,len(body),4093)]
        wire=b'Transfer-Encoding: chunked\r\n\r\n'+b''.join(b'%x\r\n'%len(p)+p+b'\r\n' for p in pieces)+b'0\r\n\r\n'
    else:
        wire=b'Content-Length: %d\r\n\r\n'%len(body)+body
    res=sp.run(cmd+['tts',text],input=b'HTTP/1.1 %d Test\r\n'%status+wire,capture_output=True,timeout=20)
    assert res.returncode==expected,(res.returncode,expected,text[:30])
    if expected==26:
        assert not res.stderr and not res.stdout
        return None
    request,rest=res.stderr.split(b'\r\n',1)
    assert request==b'POST /v1/audio/speech HTTP/1.1'
    headers,raw=rest.split(b'\r\n\r\n',1)
    assert b'Authorization: Bearer sk-fixtureonly\r\n' in headers+b'\r\n'
    assert b'Content-Length: %d'%len(raw) in headers
    obj=json.loads(raw)
    assert obj['model']=='gpt-4o-mini-tts' and obj['response_format']=='pcm' and obj['voice']
    assert obj['input']==text and 'own language' in obj['instructions']
    assert b'sk-fixtureonly' not in res.stdout
    return res.stdout
pcm=bytes(range(256))*94+b'\0\0'
assert tts('Der Himmel ist blau, weil kurzes Licht stärker streut.',pcm)==pcm
assert tts('Grüße aus Köln!',pcm,chunked=True)==pcm
full=bytes(1920000)
assert tts('Lang.',full,chunked=True)==full
for code,expected in [(401,21),(403,22),(404,23),(429,24),(500,19)]:
    assert tts('Hallo.',b'{"error":"x"}',code,expected)==b''
tts('Zu lang.',full+b'\0\0',expected=25,chunked=True)
tts('Ungerade.',b'\0\0\0',expected=25)
tts('Leer.',b'',expected=25)
for bad in ('','x'*401,'Zwei  Leerzeichen','Zeile\nzwei','Ende ',' Anfang'):
    tts(bad,pcm,expected=26)
print('Speech synthesis request, binary PCM, limits and HTTP errors PASS')
