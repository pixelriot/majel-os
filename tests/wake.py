"""Exercise the local activation gate without a microphone or API key."""
import contextlib
import io
from unittest.mock import Mock
from voice_link import Listener

ui=Mock(pending=False,draft=None,generation=1)
ui.input.return_value=b'UI'
listener=Listener(ui)
listen=b'LISTEN\n'
wake=b'WAKE 15\n'

def heard(text):
    listener.results.put((listener.counter,text,None))
    return listener.poll()

with contextlib.redirect_stdout(io.StringIO()) as log:
    assert listener.start(wake=True)==wake
    assert heard('Mein Computer ist kaputt.')==wake
    assert heard('Computerraum')==wake
    listener.feed(b'VOICE SILENCE')
    assert listener.poll()==b'' and not listener.busy
    assert 'kaputt' not in log.getvalue() and 'Computerraum' not in log.getvalue()
    ui.input.assert_not_called()

    assert listener.start(wake=True)==wake
    assert heard('COMPUTER, zeig den Akku.')==b'UI'
    ui.input.assert_called_once_with('zeig den Akku.')
    ui.input.reset_mock()

    assert listener.start(wake=True)==wake
    assert heard('Computer?')==listen
    assert heard('Zeig die CPU')==b'UI'
    ui.input.assert_called_once_with('Zeig die CPU')
    ui.input.reset_mock()

    for phrase in ('Computer /exit','Computer, CLEAR'):
        assert listener.start(wake=True)==wake
        assert heard(phrase)==b''
    assert listener.start(wake=True)==wake
    assert listener.cancel()==b'STOPMIC\n'
    assert listener.start()==b''
    listener.feed(b'VOICE SILENCE')
    assert not listener.busy
    assert listener.start(wake=True)==wake
    assert listener.cancel()==b'STOPMIC\n'
    assert heard('Computer, zeig den Akku')==b''
    assert listener.start(wake=True)==wake
    ui.generation+=1
    assert heard('Computer')==b''
    ui.input.assert_not_called()

    assert listener.start(wake=True)==wake
    listener.wake_until-=6
    assert heard('falsch')==b'WAKE 9\n'
    listener.wake_until-=10
    assert heard('falsch')==b'' and not listener.busy
    assert listener.start(wake=True)==wake
    listener.feed(b'VOICE SILENCE')
    assert not listener.busy
    assert listener.start()==listen
    assert heard('Zeig den Speicher')==b'UI'
    ui.input.assert_called_once_with('Zeig den Speicher')
print('Local wake word PASS')

# Terminal command through the real USB session loop.
import os
import pty,tty
import time
import usb_link

with contextlib.ExitStack() as stack:
    host,device=pty.openpty()
    tty.setraw(device)
    stack.callback(os.close,host)
    stack.callback(os.close,device)
    reader,writer=os.pipe()
    keyboard=stack.enter_context(os.fdopen(reader,'rb'))
    with os.fdopen(writer,'wb') as keys:
        keys.write(b'/wake\n')
    os.write(device,b'TP-HERO2LTE 1\nACK DEV\n')
    with contextlib.redirect_stdout(io.StringIO()):
        assert usb_link.session(host,time.monotonic()+0.4,keyboard,True)
    os.set_blocking(device,False)
    assert os.read(device,4096).endswith(b'SHOW\nWAKE 15\n')
print('Wake terminal command PASS')

# Persistent mode must re-arm, but never let a button bypass the word.
with contextlib.redirect_stdout(io.StringIO()):
    listener=Listener(ui)
    ui.input.reset_mock()
    assert not listener.active and listener.service()==b''
    assert listener.mode(True)==b'ACTIVE\n'
    assert listener.service()==wake
    listener.feed(b'VOICE WAIT')
    assert listener.service()==b'KEEP\n'
    listener.feed(b'VOICE SILENCE')
    assert listener.service()==wake
    assert heard('Zeig den Akku')==b''
    assert listener.start()==wake
    assert heard('Zeig den Akku')==b''
    ui.input.assert_not_called()
    assert listener.service()==wake
    assert heard('Computer, zeig den Akku')==b'UI'
    ui.input.assert_called_once_with('zeig den Akku')
    ui.pending=True
    assert listener.service()==b''
    ui.pending=False
    assert listener.service()==wake
    assert heard('Computer?')==listen
    assert heard('Zeig die CPU')==b'UI'
    assert listener.service()==wake
    assert listener.mode(False)==b'STOPMIC\nPASSIVE\n'
    listener.feed(b'VOICE SILENCE')
    assert not listener.active and listener.service()==b''
    assert listener.start()==listen
    assert heard('Zeig den Akku')==b'UI'
    listener.mode(True)
    assert listener.service()==wake
    listener.feed(b'ERR MIC TIMEOUT')
    assert listener.service()==b'PASSIVE\n'
    assert not listener.active and listener.service()==b''
print('Active and passive modes PASS')
