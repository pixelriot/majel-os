"""Receive one explicit, bounded mic capture and run local German ASR."""
import math
import os
from pathlib import Path
import queue
import re
import subprocess
import tempfile
import threading
import time

def transcribe(raw):
    env=os.environ.copy()
    env.pop('OPENAI_API_KEY',None)
    with tempfile.TemporaryDirectory(prefix='tp-voice-') as tmp:
        audio=Path(tmp)/'voice.wav'
        subprocess.run(['sox','-R','-t','raw','-B','-e','signed-integer','-b','16',
                        '-r','48000','-c','1','-',str(audio),'highpass','80','trim',
                        '0.25','rate','16000','gain','-n','-3'],
                       input=raw,check=True,timeout=10,env=env)
        return subprocess.check_output(
            ['hex','transcribe','--model','parakeet_v3','--language','de',str(audio)],
            text=True,timeout=35,env=env).strip()

class Listener:
    def __init__(self,computer):
        self.computer=computer
        self.busy=False
        self.data=None
        self.results=queue.Queue()
        self.until=0
        self.counter=0
        self.active=False
        self.mode_dirty=False
        self.renew=False

    def mode(self,active):
        if self.active==active:
            return b''
        packet=self.cancel()
        self.active=active
        self.mode_dirty=False
        print('Aktiv. Jeden Auftrag mit „Computer“ beginnen.' if active else
              'Passiv. SPEAK oder /listen startet eine Aufnahme.',flush=True)
        return packet+(b'ACTIVE\n' if active else b'PASSIVE\n')

    def service(self):
        packet=self.poll()
        if self.mode_dirty:
            self.mode_dirty=False
            return packet+b'PASSIVE\n'
        if self.renew:
            self.renew=False
            if self.active and self.busy and not self.cancelled:
                return packet+b'KEEP\n'
        ui=self.computer
        if self.active and not packet and not self.busy and not (
                ui and (ui.pending or ui.draft is not None)):
            return self.start(wake=True)
        return packet

    def start(self,wake=False):
        if self.busy or (self.computer and
                         (self.computer.pending or self.computer.draft is not None)):
            print('Bitte laufende Anfrage oder Entwurf abschließen.',flush=True)
            return b''
        self.remaining=3 if wake or self.active else 0
        self.wake_until=time.monotonic()+15
        self.cancelled=False
        self.generation=self.computer.generation if self.computer else None
        return self._capture()

    def cancel(self):
        if self.busy:
            self.cancelled=True
            print('Spracheingabe abgebrochen.',flush=True)
            return b'STOPMIC\n'
        return b''

    def _capture(self):
        wait=0
        if self.remaining:
            wait=math.ceil(self.wake_until-time.monotonic())
            if wait<=0:
                self.fail('Aktivierungszeit abgelaufen.')
                return b''
            print(f'Warte bis zu {wait} s auf „Computer“. Abbruch mit /stop.',flush=True)
        self.busy=True
        self.counter+=1
        self.until=time.monotonic()+21+wait
        if wait:
            return f'WAKE {wait}\n'.encode()
        return b'LISTEN\n'

    def fail(self,message,fatal=True):
        if fatal and self.active:
            self.active=False
            self.mode_dirty=True
            print('Mikrofonfehler. Zurück auf passiv.',flush=True)
        self.busy=False
        self.data=None
        print(message,flush=True)

    def feed(self,line):
        if not self.busy:
            return
        # Drain the current transfer before allowing a fresh request.
        if self.cancelled:
            if line in (b'VOICE END',b'VOICE SILENCE') or line.startswith(b'ERR MIC'):
                self.fail('Spracheingabe beendet.',fatal=False)
            return
        if line.startswith(b'ERR MIC'):
            self.fail(line.decode('ascii','replace'))
        elif line==b'VOICE WAIT' and self.active and self.data is None:
            self.renew=True
            self.until=time.monotonic()+36
        elif line==b'VOICE LISTENING':
            print('Mikrofon aktiv. Jetzt „Computer“ und den Auftrag sagen.' if self.remaining else
                  'Mikrofon aktiv. Jetzt sprechen (max. 10 s).',flush=True)
        elif line==b'VOICE SILENCE':
            if self.active:
                self.busy=False
            elif self.remaining:
                self.fail('Aktivierung beendet. Keine Sprache erkannt.')
            else:
                self.fail('Keine Sprache erkannt. Erneut auf SPEAK tippen.')
        elif line.startswith(b'VOICE BEGIN'):
            count=line[12:]
            if (self.data is not None or not line.startswith(b'VOICE BEGIN ') or
                    len(count)!=6 or not count.isdigit() or
                    not 12000<int(count)<=480000 or int(count)%960):
                self.fail('Ungültige Aufnahmelänge.')
                return
            self.expected=int(count)*2
            self.data=bytearray()
        elif line==b'VOICE END':
            if self.data is None or len(self.data)!=self.expected:
                self.fail('Aufnahme unvollständig.')
                return
            raw,self.data=self.data,None
            self.until=time.monotonic()+50
            ticket=self.counter
            def listen():
                try:
                    self.results.put((ticket,transcribe(raw),None))
                except (OSError,ValueError,subprocess.SubprocessError) as err:
                    self.results.put((ticket,None,str(err)))
            print(f'Mikrofon aus nach {len(raw)/96000:.2f} s. Lokale Erkennung ...',flush=True)
            threading.Thread(target=listen,daemon=True).start()
        elif self.data is not None:
            try:
                block=bytes.fromhex(line[6:].decode('ascii'))
                if len(block)!=240 or len(self.data)>=self.expected:
                    raise ValueError
                self.data.extend(block)
            except ValueError:
                self.fail('Ungültiger Audioblock.')

    def poll(self):
        if self.busy and time.monotonic()>self.until:
            self.fail('Zeitlimit für Spracheingabe erreicht.')
        try:
            ticket,text,error=self.results.get_nowait()
        except queue.Empty:
            return b''
        if not self.busy or ticket!=self.counter:
            return b''
        self.busy=False
        ui=self.computer
        if self.cancelled or (ui and (ui.pending or ui.draft is not None
                                      or ui.generation!=self.generation)):
            return b''
        if error:
            self.fail(error)
            return b''
        text=' '.join((text or '').split())
        if self.remaining:
            # Only a separate first word can unlock a request. Unmatched
            # transcripts never reach the terminal or the display model.
            match=re.fullmatch(r'computer(?:[\s,.!?:;…–—-]+(.*))?',text,re.IGNORECASE)
            if not match:
                if self.active:
                    return b''
                self.remaining-=1
                if self.remaining:
                    return self._capture()
                self.fail('Kein „Computer“ erkannt. Aktivierung beendet.')
                return b''
            self.remaining=0
            text=match[1] or ''
            if not text:
                print('„Computer“ erkannt. Bei MIC ON den Auftrag sprechen.',flush=True)
                return self._capture()
        if not text:
            self.fail('Keine Sprache erkannt.',fatal=False)
            return b''
        print('Erkannt:',text,flush=True)
        # Spoken words are a display request, never terminal commands.
        if ui and not text.startswith('/') and text.lower()!='clear':
            return ui.input(text)
        return b''
