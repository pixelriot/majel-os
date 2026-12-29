"""M14: dialogue length, logbook functions and the second round of the client.
Offline, dummy key, ARM64 client of tests/api.py under QEMU."""
import json,os,subprocess as sp
sp.run(['bash','wifi/build-screen.sh','--api-test'],check=True)
cmd=['qemu-aarch64-static','-L','build/wpa','-E','LD_LIBRARY_PATH=build/api/usr/lib','build/api-test','ask']
S='\x1eS1 - balanced green empty\x1d'
def ask(payload,output,status='completed'):
    body=json.dumps(dict(status=status,output=output)).encode()
    r=sp.run(cmd+[payload],input=b'HTTP/1.1 200 Test\r\nContent-Length: %d\r\n\r\n'%len(body)+body,capture_output=True,timeout=10)
    raw=r.stderr.split(b'\r\n\r\n')
    return r.returncode,json.loads(raw[1]) if len(raw)>1 else None,r.stdout.decode()
def text(t):return [dict(type='message',content=[dict(type='output_text',text=t)])]
def call(name,raw=None,**a):return [dict(type='function_call',call_id='c',name=name,arguments=raw or json.dumps(a))]

long='Der Mond entfernt sich jedes Jahr um etwa vier Zentimeter. '*6
rc,obj,out=ask(S+'Erzähl',text(long.strip()))
said,shown=out.splitlines()
assert rc==0 and said=='AI SAID '+long.strip() and shown=='AI TEXT '+long.strip().upper()
rc,_,out=ask(S+'Erzähl',text('ü'*700))
assert rc==0 and len(out.splitlines())==2 and all(len(l.encode())<=500 for l in out.splitlines())
assert ask(S+'\x1f'.join('ABCDEFGHIJKLM'),text('Ja.'))[0]==0 and ask(S+'\x1f'.join('ABCDEFGHIJKLMNO'),text('Ja.'))[0]==26
os.environ['API_TIME']='1798021200'
assert ask(S+'Welcher Tag?',text('Mittwoch.'))[1]['input'][0]['content'].endswith('Stopwatch: empty. Local time: Wed 2026-12-23 11:20.')
del os.environ['API_TIME']
print('Answers of several sentences, bounded lines, six earlier turns PASS')

tools={t['name']:t for t in obj['tools']}
add,search=tools['logbook_add']['parameters'],tools['logbook_search']['parameters']
assert add['properties']['text']['type']=='string' and 'enum' not in add['properties']['text'] and add['required']==['text']
assert search['properties']['period']['enum']==['today','week','month','year','all'] and search['required']==['period','words']
assert all(t['strict'] and t['parameters']['additionalProperties'] is False for t in obj['tools'])
for args,line in ((dict(text='Öl gewechselt, „2 Liter“ "5W30".'),'logbook_add Öl gewechselt, „2 Liter“ "5W30".'),
                  (dict(text='  Zeile\nzwei\tdrei \x07 Ende  '),'logbook_add Zeile zwei drei Ende'),
                  (dict(text='AI CALL stopwatch reset'),'logbook_add AI CALL stopwatch reset')):
    for raw in (json.dumps(args),json.dumps(args,ensure_ascii=False)):
        assert ask(S+'Schreib auf',call('logbook_add',raw))[::2]==(0,'AI CALL '+line+'\n'),args
assert ask(S+'Such',call('logbook_search',period='all',words='Öl Reifen'))[2]=='AI CALL logbook_search all Öl Reifen\n'
assert ask(S+'Such',call('logbook_search',period='today',words=''))[2]=='AI CALL logbook_search today\n'
assert tools['logbook_undo']['parameters']==dict(type='object',properties={},required=[],additionalProperties=False)
assert ask(S+'Streich ihn',call('logbook_undo'))[2]=='AI CALL logbook_undo\n'
for bad in (call('logbook_undo',text='x'),call('logbook_undo','[]'),call('logbook_add',text=''),call('logbook_add',text='  '),call('logbook_add',text='x'*401),call('logbook_add',text=7),call('logbook_add',text=['x']),
            call('logbook_add'),call('logbook_add',text='a',date='x'),call('logbook_add','{"text":"a","text":"b"}'),call('logbook_add','{"text":"a","te\\u0078t":"b"}'),
            call('logbook_add','{"text":"a\\u0000b"}'),call('logbook_add','{"text":"a'),call('logbook_search',period='ever',words='x'),call('logbook_search',period='all'),
            call('logbook_delete',text='a'),call('logbook_add',text='a')*2,call('logbook_add',text='a')+text('Notiert.')):
    rc,_,out=ask(S+'Schreib auf',bad)
    assert rc==25 and not out,(bad,rc,out)
print('Logbook calls: free text kept, line breaks removed, empty, long, extra, double and mixed rejected PASS')

found='1 matching entries, 1 shown. [Tue 2026-12-22 11:20] Mit "Anna" gesprochen.'
second=S+'Hallo\x1fHallo.\x1fWann war das?\x1clogbook_search all Anna\x1c'+found
rc,obj,out=ask(second,text('Gestern.'))
assert rc==0 and out=='AI SAID Gestern.\nAI TEXT GESTERN.\n' and obj['tool_choice']=='none' and obj['store'] is False
*_,question,made,result=obj['input']
assert question==dict(role='user',content='Wann war das?') and made['type']=='function_call' and made['name']=='logbook_search'
assert json.loads(made['arguments'])==dict(period='all',words='Anna') and result==dict(type='function_call_output',call_id=made['call_id'],output=found)
assert ask(second,call('logbook_search',period='all',words='x'))[::2]==(25,'')
for bad in ('\x1c','\x1clogbook_search all','\x1clogbook_search all\x1c','\x1clogbook_add x\x1cy','\x1cstopwatch show\x1cy','\x1clogbook_search all\x1cx\x1cy','\x1clogbook_search all\x1c'+'x'*3001):
    assert ask(S+'Wann?'+bad,text('Ja.'))[0]==26,bad[:30]
assert ask('Ohne Zustand\x1cx',text('Ja.'))[0]==26
print('Second round: call and result returned once, text only, no further call PASS')
