"""Host-only natural language interface to the existing Galaxy display protocol."""
import argparse
import credentials
import getpass
import http.client
import json
import os
import queue
import re
import sys
import threading
from dev_console import Dialog, HOME, SCREENS, frame

MODEL = 'gpt-6-luna'
INSTRUCTIONS = """Return a complete Galaxy screen as plain uppercase lines. Example:
TITLE SYSTEM
BAR CPU
BAR RAM
BAR BATTERY BAT
GRAPH CPU
Use TITLE first, optional COLOR plus one of GREEN ORANGE BLUE RED YELLOW CYAN PURPLE PINK WHITE, then 1-5 rows. Preserve color on follow-ups. BAR CPU, BAR RAM, BAR BAT are live. GRAPH CPU shows 60s. Optional one-word label before source, e.g. BAR BATTERY BAT. TEXT UNAVAILABLE for unknown readings. Never invent data. Explicit demos only: BAR NAME 50 or GRAPH NAME 20 40 60 (2-20 integers 0..100). Always write every title, label and text in English ASCII, even for German requests. title/text <=25 chars, labels <=14. Budget 1320: TEXT 120 BAR 220 GRAPH 480. Adapt current view. No markdown."""
CHARS = r'[A-Z0-9+./% -]'
SOURCES = {'CPU':'CPU','PROZESSOR':'CPU','RAM':'RAM','ARBEITSSPEICHER':'RAM',
           'MEMORY':'RAM','SPEICHER':'RAM','BAT':'BAT','AKKU':'BAT','BATTERY':'BAT'}

# Keep common German shorthand from leaking into English UI labels.
DISPLAY_EN = {'UEBERSICHT':'OVERVIEW','SYSTEMSTATUS':'SYSTEM STATUS','PROZESSOR':'CPU',
              'ARBEITSSPEICHER':'MEMORY','SPEICHER':'MEMORY','AKKU':'BATTERY',
              'VERLAUF':'HISTORY','AUSLASTUNG':'USAGE','AKTUELL':'CURRENT',
              'NICHT VERFUEGBAR':'UNAVAILABLE','BEREIT':'READY'}
def english_label(value):
    return DISPLAY_EN.get(value,value)

COLORS = {name:name for name in 'GREEN ORANGE BLUE RED YELLOW CYAN PURPLE PINK WHITE'.split()}
COLORS.update(GRÜN='GREEN', GRUEN='GREEN', BLAU='BLUE', ROT='RED', GELB='YELLOW',
              TÜRKIS='CYAN', TUERKIS='CYAN', LILA='PURPLE', VIOLETT='PURPLE',
              ROSA='PINK', WEISS='WHITE')
COLOR_WORDS=set('UND JETZT MAL BITTE MACH MACHE DAS DIE DEN DER UI FARBE AKZENTFARBE COLOR IN AUF ALLES WIEDER ÄNDERE CHANGE TO THE MAKE IT NOW PLEASE'.split())

def color_intent(line):
    words=re.findall(r'\w+',line.upper())
    found={COLORS[w] for w in words if w in COLORS}
    if len(found)!=1 or set(words)&{'NICHT','KEIN','OHNE','NOT'}:
        return None,False
    return found.pop(),all(w in COLOR_WORDS or w in COLORS for w in words)

def recolor(screen,color):
    rows=[r for r in screen.splitlines() if not r.startswith('COLOR ')]
    rows.insert(1,'COLOR '+color)
    return '\n'.join(rows)

class Problem(Exception):
    pass

def row_error(index,row,reason):
    # Escape control characters and never print a credential-like token.
    excerpt=re.sub(r'(?i)sk-[^ ]+', '[KEY]',row[:64])
    return Problem(f'Zeile {index} {ascii(excerpt)} – {reason}')

def validate(answer):
    rows=[]
    for line in answer.splitlines():
        line=' '.join(line.upper().replace('Ä','AE').replace('Ö','OE').replace('Ü','UE').split())
        if line:
            rows.append(line)
    colors=[row for row in rows if row.startswith('COLOR ') and row[6:] in COLORS]
    if len(colors)>1:
        raise Problem('Nur eine Akzentfarbe möglich.')
    if colors:
        rows.remove(colors[0])
        colors[0]='COLOR '+COLORS[colors[0][6:]]
    if not 2<=len(rows)<=6:
        raise Problem(f'Erwartet werden Titel und 1 bis 5 Zeilen. Erhalten: {len(rows)} Zeilen.')
    if not re.fullmatch('TITLE '+CHARS+'{1,25}',rows[0]):
        raise row_error(1,rows[0],'Ungültiger Titel.')
    canonical=['TITLE '+english_label(rows[0][6:]),*colors]
    height=0
    for index,row in enumerate(rows[1:],2):
        if re.fullmatch('TEXT '+CHARS+'{1,25}',row):
            height+=120
            canonical.append('TEXT '+english_label(row[5:]))
            continue
        parts=row.split()
        if len(parts)<2 or parts[0] not in ('BAR','GRAPH'):
            raise row_error(index,row,'Erwartet wird BAR, GRAPH oder TEXT.')
        kind,name,*values=parts
        if not values and name in SOURCES:
            values=[SOURCES[name]]
            if len(name)>14:
                name=values[0]
        name=english_label(name).replace(' ','-')
        if not re.fullmatch('[A-Z0-9./%+-]{1,14}',name):
            raise row_error(index,row,'Beschriftung muss 1 bis 14 Zeichen lang sein.')
        if len(values)==1:
            values=[SOURCES.get(values[0],values[0])]
        numeric=all(re.fullmatch(r'[0-9]{1,3}',v) and int(v)<=100 for v in values)
        if kind=='BAR' and len(values)==1 and (values[0] in ('CPU','RAM','BAT') or numeric):
            height+=220
        elif kind=='GRAPH' and (values==['CPU'] or (numeric and 2<=len(values)<=20)):
            height+=480
        else:
            raise row_error(index,row,'Ungültige Datenreihe.')
        canonical.append(' '.join([kind,name,*values]))
    if height>1320:
        raise Problem('Ansicht zu groß.')
    return '\n'.join(canonical)

def request(key,question,screen):
    payload=dict(model=MODEL, store=False, reasoning={'effort':'none'},max_output_tokens=160,
                 instructions=INSTRUCTIONS,input=f'View:\n{screen}\nRequest: {question}')
    conn=http.client.HTTPSConnection('api.openai.com',timeout=12)
    try:
        conn.request('POST','/v1/responses',json.dumps(payload),
                     {'Content-Type':'application/json','Authorization':'Bearer '+key})
        response=conn.getresponse()
        if response.status!=200:
            hint={401:'API-Key prüfen',403:'Projektzugriff prüfen',404:'Modellzugriff prüfen',
                  429:'API-Guthaben oder Anfragelimit prüfen'}.get(response.status,'Anfrage fehlgeschlagen')
            raise Problem(f'OpenAI HTTP {response.status} – {hint}')
        result=json.loads(response.read())
    except (OSError,http.client.HTTPException,ValueError) as e:
        raise Problem('API-Verbindung oder Antwort fehlerhaft.') from e
    finally:
        conn.close()
    if result.get('status')!='completed':
        raise Problem('Antwort unvollständig.')
    answer=''.join(c['text'] for item in result['output'] if item['type']=='message'
                   for c in item['content'] if c['type']=='output_text')
    usage=result['usage']
    return answer,usage['input_tokens'],usage['output_tokens']

class Computer(Dialog):
    def __init__(self,key):
        super().__init__()
        self.key=key
        self.screen=''
        self.in_tokens=self.out_tokens=0
        self.pending=False
        self.responses=queue.Queue()
        self.generation=0

    def stats(self):
        cost=(self.in_tokens*.10+self.out_tokens*.50)/1e6
        print(f'Sitzung: {self.in_tokens} Eingabe / {self.out_tokens} Ausgabe · ca. {cost:.6f} USD',flush=True)

    def complete(self,result,requested=None):
        answer,i,o=result
        self.in_tokens+=i
        self.out_tokens+=o
        self.stats()
        screen=validate(answer)
        previous=next((r[6:] for r in self.screen.splitlines() if r.startswith('COLOR ')),None)
        if requested or (previous and '\nCOLOR ' not in screen):
            screen=recolor(screen,requested or previous)
        self.screen=screen
        self.current='ai'
        print(self.screen,flush=True)
        return frame(self.screen+'\nBUTTON SPEAK')

    def start(self):
        print('SPEAK oder /listen: automatisches Sprachende (max. 10 s), lokal erkannt, Text an OpenAI. Lokal: /status /cpu /farben /swap /screenshot /reset /kosten /exit',flush=True)
        return frame(self.screen+'\nBUTTON SPEAK')

    def display(self,name):
        self.generation+=1
        self.screen=SCREENS[name].split('\nBUTTON')[0]
        return super().display(name)

    def input(self,line):
        line=line.strip()
        cmd=line.lower()
        if cmd=='/swap':
            return b'SWAP\n'
        if cmd=='/farben':
            self.generation+=1
            self.draft=None
            self.current='chart'
            return frame('TITLE COLOR TEST\nCHART')
        color,only_color=color_intent(line)
        if color and only_color and self.screen and self.draft is None:
            self.generation+=1
            self.screen=recolor(self.screen,color)
            self.current='ai'
            print('COLOR '+color+' (lokal)',flush=True)
            return frame(self.screen+'\nBUTTON SPEAK')
        if cmd=='/kosten':
            self.stats()
            return b''
        if cmd=='/reset':
            self.generation+=1
            self.screen=HOME
            self.current='ai'
            self.draft=None
            return frame(HOME+'\nBUTTON SPEAK')
        if cmd=='/system':
            self.generation+=1
            self.screen=''
        if cmd=='clear' or cmd.startswith('/') or self.draft is not None:
            self.generation+=1
            if cmd=='clear':
                self.screen=''
            return super().input(line)
        if not line:
            return b''
        if self.pending or len(line)>400 or line.startswith(('sk-', 'OPENAI_API_KEY=')):
            print('Nicht gesendet. Eine Anfrage gleichzeitig, maximal 400 Zeichen. Keine Schlüssel eingeben.')
            return b''
        generation=self.generation
        context=self.screen
        def ask():
            try:
                reply=request(self.key,line,context)
            except Problem as e:
                reply=e
            except Exception:
                reply=Problem('Unerwartetes API-Format.')
            self.responses.put((generation,reply,color))
        self.pending=True
        threading.Thread(target=ask,daemon=True).start()
        return b''

    def poll(self):
        try:
            generation,reply,color=self.responses.get_nowait()
        except queue.Empty:
            return b''
        self.pending=False
        try:
            if isinstance(reply,Problem):
                raise reply
            if generation==self.generation:
                return self.complete(reply,color)
            self.in_tokens+=reply[1]
            self.out_tokens+=reply[2]
        except Problem as e:
            print(e,'Ansicht bleibt erhalten.',flush=True)
        return b''

def prepare(replace=False):
    override=os.environ.pop('OPENAI_API_KEY','').strip()
    key='' if replace else override
    if not key and not replace:
        try:
            key=credentials.load()
        except RuntimeError as err:
            print(err,flush=True)
    entered=not key
    if entered:
        if not sys.stdin.isatty():
            raise RuntimeError('Kein API-Key verfügbar.')
        key=getpass.getpass('OpenAI API-Key (verdeckt, im Schlüsselbund speichern): ').strip()
    if not key or not key.isascii() or not key.isprintable():
        raise RuntimeError('API-Key fehlt oder ungültig.')
    computer=Computer(key)
    print(f'{MODEL} – API-Verbindung prüfen ...',flush=True)
    try:
        _,tokens_in,tokens_out=request(key,'Return only TITLE COMPUTER and TEXT READY on separate lines.','')
    except Problem as e:
        if 'HTTP 401' in str(e) and not entered and not override:
            raise RuntimeError('Key abgelehnt. Wechsel mit python3 host/ai_console.py --replace-key') from e
        raise RuntimeError(str(e)) from e
    if entered:
        try:
            credentials.save(key)
            print('API-Key im Schlüsselbund gespeichert.',flush=True)
        except RuntimeError as err:
            if replace:
                raise
            print(err,'Key gilt nur für diese Sitzung.',flush=True)
    # The preflight checks access before flashing. The device always starts
    # on the same local home screen, independent of the model's response.
    computer.complete((HOME,tokens_in,tokens_out))
    return computer

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    group=parser.add_mutually_exclusive_group()
    group.add_argument('--forget-key',action='store_true',help='Key lokal aus dem Schlüsselbund entfernen')
    group.add_argument('--replace-key',action='store_true',help='Neuen Key mit einer API-Anfrage prüfen und speichern')
    args=parser.parse_args()
    try:
        if args.forget_key:
            credentials.forget()
            print('Kein Key mehr im MAJEL-Schlüsselbund-Eintrag.')
            sys.exit(0)
        ui=prepare(replace=args.replace_key)
        if args.replace_key:
            sys.exit(0)
        while True:
            user=input('> ')
            if user.strip()=='/exit':
                break
            packet=ui.input(user)
            while ui.pending:
                import time
                time.sleep(.05)
                ui.poll()
            if packet:
                print(packet.decode())
    except (EOFError,KeyboardInterrupt):
        pass
    except RuntimeError as err:
        raise SystemExit(str(err))
