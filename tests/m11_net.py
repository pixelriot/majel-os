"""M11 stand-in for the network worker. No network. Counts every start in
'net-calls' and speaks the pipe protocol of wifi/internet.c and lab-net.
'ask-log' holds a logbook search the model asks for, 'ask-hold' delays the first
and 'ask-hold2' the second round. 'log-sent' gets the entries of the second."""
import sys,time
from pathlib import Path
kind=sys.argv[-1] if sys.argv[1:] else 'ask'
with open('net-calls','a') as out:out.write(kind+'\n')
data=sys.stdin.buffer.read()
if kind=='stt':
    assert data.startswith(b'sk-fixtureonly\nRIFF') and len(data)>1000
    print('AI HEARD Wie spät ist es?\nAI TEXT WIE SPÄT IST ES?')
elif kind=='tts':
    assert data==b'sk-fixtureonly\nEs ist zw\xc3\xb6lf.',data
    sys.stdout.buffer.write(bytes([0x34,0x12])*12000)
else:
    assert data.startswith(b'ASK2 ') and b'RIFF' not in data and len(data)<2600
    if Path('ask-late').exists():
        print('AI SAID Zu spät.\nAI TEXT ZU SPÄT.',flush=True)
        Path('ask-waiting').touch();time.sleep(20)
    found=data.split(b'\x1c')
    hold=Path('ask-hold2' if found[1:] else 'ask-hold')
    if hold.exists():
        Path('ask-waiting').touch()
        while hold.exists():time.sleep(.005)
    if found[1:]:
        Path('log-sent').write_bytes(found[2])
        print('AI SAID Im Dezember.\nAI TEXT IM DEZEMBER.\nWIFI HTTP 200');sys.exit()
    if Path('ask-log').exists():
        print('AI CALL logbook_search '+Path('ask-log').read_text()+'\nWIFI HTTP 200');sys.exit()
    print('AI SAID Es ist zwölf.\nAI TEXT ES IST ZWÖLF.\nWIFI HTTP 200')
