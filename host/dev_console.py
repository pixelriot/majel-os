"""Small host-side demo. Only display commands cross the wire."""
from usb_link import encode

HOME = 'TITLE COMPUTER\nTEXT READY'
SCREENS = {
    'home': HOME+'\nBUTTON SPEAK',
    'status': """TITLE SYSTEM
TEXT GALAXY S7 EDGE / LIVE
BAR CPU CPU
BAR MEMORY RAM
BAR BATTERY BAT
GRAPH CPU CPU
BUTTON CPU HISTORY""",
    'cpu': """TITLE CPU HISTORY
TEXT LAST 60 SECONDS
GRAPH CPU CPU
BAR NOW CPU
BUTTON SYSTEM""",
    'demo': """TITLE POWER
TEXT EXAMPLE / LAST 12 HOURS
GRAPH WATTS 12 14 12 25 19 34 31 64 42 23 19 16
BAR SOLAR 73
BAR GRID 27
BUTTON SYSTEM"""
}
HELP="""/status   Live-Werte des Galaxy
/cpu      CPU-Verlauf
/demo     Beispiel mit simulierten Werten
/system   Lokale Konsole
/screenshot   PNG auf dem Rechner speichern
/exit     Zurück ins Recovery
Freitext erscheint sofort. Eigene Ansicht mit CLEAR beginnen und SHOW abschließen.
Lauter oder Schaltfläche für die nächste Ansicht, Leiser für die Übersicht."""

def clean(line):
    return ' '.join(encode(word) for word in line.split()).strip()

def frame(rows):
    return f'CLEAR\n{rows}\nSHOW\n'.encode('ascii')

class Dialog:
    def __init__(self):
        self.current='status'
        self.draft=None

    def display(self,name):
        self.draft=None
        self.current=name
        return frame(SCREENS[name])

    def start(self):
        print(HELP,flush=True)
        return self.display('home')

    def event(self,line):
        if self.current=='system':
            return b''
        if self.draft is not None:
            return b''
        if line==b'KEY DOWN':
            return self.display('status')
        if line in (b'BUTTON 1',b'KEY UP'):
            return self.display('cpu' if self.current=='status' else 'status')
        return b''

    def input(self,line):
        line=line.strip()
        cmd=line.lower()
        if cmd=='/exit':
            return b'EXIT\n'
        if cmd=='/system':
            self.draft=None
            self.current='system'
            return b'SYSTEM\n'
        if cmd.startswith('/'):
            if cmd[1:] in SCREENS:
                return self.display(cmd[1:])
            print(HELP,flush=True)
            return b''
        if cmd=='clear':
            self.draft=[]
            print('Entwurf begonnen. TITLE, TEXT, BAR, GRAPH oder BUTTON eingeben.',flush=True)
            return b''
        if self.draft is not None:
            if cmd=='show':
                self.current='custom'
                rows='\n'.join(self.draft)
                self.draft=None
                return frame(rows)
            row=clean(line)
            if (not row.startswith(('TITLE ','TEXT ','BAR ','GRAPH ','BUTTON ','COLOR '))
                    or len(row)>271 or len(self.draft)>=14):
                print('Ungültige Zeile oder Entwurf zu groß.',flush=True)
            else:
                self.draft.append(row)
            return b''
        msg=encode(line)
        if not msg:
            return b''
        self.current='custom'
        return frame(f'TITLE MESSAGE\nTEXT {msg}\nBUTTON SYSTEM')
