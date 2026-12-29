#!/usr/bin/env python3
"""Put the live picture for Windows together: a folder with its own Python, nothing to install.
The parts come from python.org and pypi.org and are checked against the hashes below.
The signing key is never put in.  Result: build/majel-livebild-windows.zip"""
import hashlib
from pathlib import Path
import shutil
import urllib.request
import zipfile

ROOT=Path(__file__).resolve().parent.parent
CACHE=ROOT/'build/windows-parts'
NAME='majel-livebild'
FILES='https://files.pythonhosted.org/packages/'
PYTHON=('https://www.python.org/ftp/python/3.14.11/python-3.14.11-embed-amd64.zip','52b9775fe08eb7344068fb2ea161482cd78fdccbbe921603271cd60aaaec5964')
WHEELS=(
    (FILES+'6e/29/deab82fac6d2f97d425aa2dbd6644d363a134b31ee8ecf749e9a30656634/pygame_ce-2.5.9-cp314-cp314-win_amd64.whl','9ae2f53d4da3131bbb826e10dcc8d4652fe133c74f83418be9d9cd353db6482a'),
    (FILES+'48/1d/aeee1f52708337ff427aefb5b69e9eb32f78c03cae4bfdaa6c3740fe0d0a/numpy-2.6.0-cp314-cp314-win_amd64.whl','5b527e3b2b601d6c9cd38ff18bdc06c8a78f22d79f2c691044d0e21302c57774'),
    (FILES+'a7/06/1c3e01e3ba14c39f6d10bfbac52753b7e22259e38088e5cfe1d704918690/cffi-2.1.1-cp314-cp314-win_amd64.whl','3222ba5d678f80a030e6afbcc33dc1ae5cb45facabb61cee2c7016b8432fde48'),
    (FILES+'18/83/bf4889a36372945397435ab22b9129de03c8c3c6ae5f511fdb160e97797f/cryptography-51.0.1-cp311-abi3-win_amd64.whl','4cff43c6fde29acf0466adca952a9be5832e08fc4486d2e2bc500578b15c4854'),
    (FILES+'07/bc/587a445451b253b285629263eb51c2d8e9bcea4fc97826266d186f96f558/pyserial-3.5-py2.py3-none-any.whl','c4451db6ba391ca6ca299fb3ec7bae67a5c55dde170964c7a14ceefec02f2cf0'),
)
APP=('live_windows.py','live.py','signing.py')
START='''@echo off
chcp 65001 >nul
cd /d "%~dp0"
python\\python.exe app\\live_windows.py %*
if not "%errorlevel%"=="0" pause
'''
README='''MAJEL OS · Livebild unter Windows 10 und 11 (64 Bit)

1. Den ganzen Ordner auf den Rechner kopieren. Nicht aus der ZIP-Datei heraus starten.
2. Die Datei lab.key in diesen Ordner legen, neben „Livebild starten.bat“.
3. Das Galaxy mit laufendem MAJEL OS per USB-Datenkabel anschließen.
4. „Livebild starten.bat“ doppelklicken. Das Fenster „MAJEL OS“ teilen.

F: Vollbild an und aus. Q: beenden. Der Ton kommt nur aus dem Galaxy.
Alles auf dem Display ist zu sehen, auch Netzname, Antworten und Logbuch.

lab.key
  Wer diese Datei und das Galaxy hat, kann darauf eigene Programme starten.
  Nicht per E-Mail oder Chat verschicken, nicht in einen Cloud-Ordner legen.
  Nach dem Kopieren vom USB-Stick löschen.

Kein COM-Port
  Im Geräte-Manager unter „Anschlüsse (COM & LPT)“ oder „Modems“ sollte ein „Serielles USB-Gerät“
  erscheinen, sobald das Galaxy angeschlossen ist. Steht es stattdessen mit gelbem
  Zeichen unter „Andere Geräte“, hilft der „Samsung Android USB Driver“ von
  developer.samsung.com. Danach das Kabel neu anstecken.
  Erscheint ein COM-Port, aber das Livebild findet ihn nicht: in einer
  Eingabeaufforderung in diesem Ordner "Livebild starten.bat" --port COM5
  mit der passenden Nummer.

Windows blockiert den Start
  „Der Computer wurde durch Windows geschützt“: Weitere Informationen, Trotzdem ausführen.
  „DLL load failed“ oder „Anwendungssteuerungsrichtlinie“: Die Smart App Control von
  Windows 11 lässt unsignierte Programmteile nicht zu. Ihr Zustand steht unter
  Windows-Sicherheit, App- und Browsersteuerung. Auf einem verwalteten Firmenrechner
  entscheidet die IT darüber.
'''

def part(url,digest):
    path=CACHE/url.rsplit('/',1)[1]
    if not path.exists() or hashlib.sha256(path.read_bytes()).hexdigest()!=digest:
        with urllib.request.urlopen(url,timeout=60) as answer:data=answer.read()
        if hashlib.sha256(data).hexdigest()!=digest:raise SystemExit(f'Prüfsumme falsch: {url}')
        path.write_bytes(data)
    return path

def build(target):
    CACHE.mkdir(parents=True,exist_ok=True)
    folder=target/NAME
    # Never throws away a folder somebody already put a key into.
    if (folder/'lab.key').exists():raise SystemExit(f'{folder} enthält einen Schlüssel. Bitte zuerst verschieben.')
    shutil.rmtree(folder,ignore_errors=True)
    with zipfile.ZipFile(part(*PYTHON)) as z:z.extractall(folder/'python')
    for wheel in WHEELS:
        with zipfile.ZipFile(part(*wheel)) as z:z.extractall(folder/'python/packages')
    for name in ('pygame/examples','pygame/docs','pygame/tests'):shutil.rmtree(folder/'python/packages'/name,ignore_errors=True)
    paths,=(folder/'python').glob('python*._pth')
    paths.write_text(f'{paths.stem}.zip\n.\npackages\n..\\app\n')
    (folder/'app').mkdir()
    for name in APP:shutil.copyfile(ROOT/'host'/name,folder/'app'/name)
    (folder/'Livebild starten.bat').write_bytes(START.replace('\n','\r\n').encode())
    (folder/'LIES MICH.txt').write_bytes(b'\xef\xbb\xbf'+README.replace('\n','\r\n').encode())
    archive=target/'majel-livebild-windows.zip'
    with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as z:
        for path in sorted(folder.rglob('*')):
            if path.is_file():z.write(path,path.relative_to(target))
    return archive

if __name__=='__main__':
    archive=build(ROOT/'build')
    print(archive,archive.stat().st_size,hashlib.sha256(archive.read_bytes()).hexdigest())
