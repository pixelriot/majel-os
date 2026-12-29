import os,json,time
from unittest.mock import patch
import ai_console as ai

def get_reply(ui):
    for _ in range(100):
        if not ui.responses.empty():
            return ui.poll()
        time.sleep(.01)
    raise AssertionError('timeout')

with patch.dict(os.environ,OPENAI_API_KEY='test-only'),patch('http.client.HTTPSConnection') as conn:
    response=conn.return_value.getresponse.return_value
    response.status=200
    def answer(text):
        response.read.return_value=json.dumps(dict(status='completed',
            output=[dict(type='message',content=[dict(type='output_text',text=text)])],
            usage=dict(input_tokens=250,output_tokens=25))).encode()
    answer('TITLE SYSTEM\nBAR CPU')
    ui=ai.prepare()
    assert ui.start()==b'CLEAR\nTITLE COMPUTER\nTEXT READY\nBUTTON SPEAK\nSHOW\n'
    answer('TITLE PROCESSOR\nGRAPH LOAD CPU')
    assert ui.input('Als Verlauf')==b''
    assert get_reply(ui)==b'CLEAR\nTITLE PROCESSOR\nGRAPH LOAD CPU\nBUTTON SPEAK\nSHOW\n'
    payload=json.loads(conn.return_value.request.call_args.args[2])
    assert not payload['store'] and payload['max_output_tokens']==160
    assert 'English ASCII' in payload['instructions']
    assert ai.HOME in payload['input'] and 'Als Verlauf' in payload['input']
    assert ui.in_tokens==500 and ui.out_tokens==50
    for invalid in ['TITLE A\nEXIT','TITLE A\nTEXT OK\nSHOW\nDEV','TITLE A\nGRAPH A CPU\nGRAPH B CPU\nGRAPH C CPU','TITLE A\nBAR A 101']:
        answer(invalid)
        ui.input('Test')
        assert not get_reply(ui) and ui.screen=='TITLE PROCESSOR\nGRAPH LOAD CPU'
    ui.input('Abbruch')
    assert ui.input('/exit')==b'EXIT\n' and not get_reply(ui)
    response.status=401
    ui.input('Fehler')
    assert not get_reply(ui)
    assert ui.input('/reset')==ui.start() and ui.screen==ai.HOME
    os.environ['OPENAI_API_KEY']='test-only'
    try:
        ai.prepare()
    except RuntimeError as err:
        assert '401' in str(err)
    else:
        raise AssertionError('invalid key')
print('AI tests PASS')

# Short rows, whitespace and explicit labels must all produce the same wire format.
expected='TITLE SYSTEM\nBAR CPU CPU\nBAR RAM RAM\nBAR BAT BAT'
assert ai.validate('Title system\r\n BAR CPU \n\nBAR  RAM\nbar bat')==expected
assert ai.validate(expected)==expected
assert ai.validate('TITLE ÜBERSICHT\nBAR ARBEITSSPEICHER\nBAR AKKU\nGRAPH CPU')==(
    'TITLE OVERVIEW\nBAR RAM RAM\nBAR BATTERY BAT\nGRAPH CPU CPU')
for malformed in ['BAR','GRAPH RAM','BAR CPU 101','EXIT','SHOW','BAR RAM EXIT','BAR GPU','TEXT '+('A'*26)]:
    try:
        ai.validate('TITLE SYSTEM\n'+malformed)
    except ai.Problem as exc:
        assert 'Zeile 2' in str(exc)
    else:
        raise AssertionError(malformed)
print('Short form and diagnostics PASS')
color_ui=ai.Computer('dummy')
color_ui.complete(('TITLE SYSTEM\nCOLOR ORANGE\nBAR RAM',10,10))
assert color_ui.input('/green')==b'CLEAR\nTITLE SYSTEM\nCOLOR GREEN\nBAR RAM RAM\nBUTTON SPEAK\nSHOW\n'
assert b'COLOR ORANGE' in color_ui.input('/orange')
print('AI color PASS')
with patch('ai_console.request',return_value=('TITLE SYSTEM\nCOLOR ORANGE\nBAR RAM',100,20)) as model:
    color_ui.input('zeige mir nur Ram verbrauch und mach das UI blau')
    assert b'COLOR BLUE\nBAR RAM RAM' in get_reply(color_ui)
    for prompt,color in [('jetzt mach das UI orange','ORANGE'),('und jetzt in rot','RED'),
                         ('mach die Farbe gelb','YELLOW'),('Color yellow','YELLOW'),
                         ('/blau','BLUE'),('grün','GREEN')]:
        assert ('COLOR '+color+'\nBAR RAM RAM').encode() in color_ui.input(prompt)
    assert model.call_count==1
    assert b'CHART' in color_ui.input('/farben')
    assert color_ui.input('/swap')==b'SWAP\n'
    assert 'COLOR BLUE' in ai.validate('TITLE SYSTEM\nCOLOR BLUE\nBAR RAM')
print('User color sequence PASS')
