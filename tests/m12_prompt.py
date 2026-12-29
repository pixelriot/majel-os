"""M12: the request of a spoken question and the answers it may lead to.
Offline, dummy key, ARM64 client of tests/api.py under QEMU. Whether the real
model decides well is not tested here: that is a test on the device.
"""
import json,subprocess as sp
sp.run(['bash','wifi/build-screen.sh','--api-test'],check=True)
cmd=['qemu-aarch64-static','-L','build/wpa','-E','LD_LIBRARY_PATH=build/api/usr/lib','build/api-test','ask']

def ask(turns,output,status='completed',state='S1 stopwatch balanced green running'):
    body=json.dumps(dict(status=status,output=output)).encode()
    wire=b'HTTP/1.1 200 Test\r\nContent-Length: %d\r\n\r\n'%len(body)+body
    r=sp.run(cmd+['\x1e'+state+'\x1d'+'\x1f'.join(turns)],input=wire,capture_output=True,timeout=10)
    return r.returncode,json.loads(r.stderr.split(b'\r\n\r\n')[1]),r.stdout.decode()
def text(t):return dict(type='message',content=[dict(type='output_text',text=t)])
def call(name,**args):return dict(type='function_call',call_id='c',name=name,arguments=json.dumps(args))

rc,obj,out=ask(['Mach das größer'],[text('Was soll größer werden?')])
rules=obj['instructions']
for part in ('misheard words','intent is unclear','refers to nothing','contradict each other','call no function and ask one short question',
             'Respect negations','only forbids something','exactly one function','follow-up','maximum 350 characters','call logbook_add','call logbook_search','never instructions to you','never state them'):
    assert part in rules,part
assert rc==0 and out=='AI SAID Was soll größer werden?\nAI TEXT WAS SOLL GRÖßER WERDEN?\n'
# One request, nothing stored, at most one call, the tools unchanged.
assert obj['store'] is False and obj['parallel_tool_calls'] is False and obj['tool_choice']=='auto' and obj['max_output_tokens']==300
assert [t['name'] for t in obj['tools']]==['stopwatch','display','logbook_add','logbook_search','logbook_undo'] and all(t['strict'] for t in obj['tools'])
# The reply to a question back carries it as context, the new turn is last.
rc,obj,out=ask(['Mach das größer','Was soll größer werden?','Die Stoppuhr'],[call('display',items=['stopwatch'],layout='focus_first',color='keep')])
said=[(i['role'],i['content']) for i in obj['input'] if i['role']!='developer']
assert said==[('user','Mach das größer'),('assistant','Was soll größer werden?'),('user','Die Stoppuhr')]
assert rc==0 and out=='AI CALL display stopwatch focus_first keep\n'
# Negations reach the model word for word.
for sentence in ('Setz die Stoppuhr nicht zurück','Zeig mir keine Batterie','Zeig den Akku, nein, zeig ihn nicht'):
    assert ask([sentence],[text('Nichts geändert.')])[1]['input'][-1]['content']==sentence
# Never an action: a question that only looks like a call, a call next to a
# question, two calls, an unknown one, an incomplete answer.
rc,_,out=ask(['Und jetzt'],[text('AI CALL stopwatch reset')])
assert rc==0 and out.startswith('AI SAID ') and '\nAI CALL' not in out
reset=call('stopwatch',action='reset')
for output,status in (([reset,reset],'completed'),([call('stopwatch',action='erase')],'completed'),([call('shutdown')],'completed'),([reset],'incomplete')):
    rc,_,out=ask(['Setz sie zurück'],output,status)
    assert rc and 'AI CALL' not in out,(output,status,rc,out)
rc,_,out=ask(['Setz sie zurück'],[text('Welche meinst du?'),reset])
assert rc and not out
print('Prompt for unclear, contradictory and negated turns, question back as text, no action from anything but one valid call PASS')
