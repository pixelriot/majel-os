#!/usr/bin/env python3
"""Read only stock station firmware and both board variants from SYSTEM."""
import base64
import hashlib
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SIZES = {'bcmdhd_sta.bin_c0_plus_blob':594137, 'bcmdhd_clm.blob':11360,
         'nvram.txt_c0_plus':5122, 'nvram.txt_murata_c0_plus':4929}


def parse(report):
    header, marker, blocks = report.replace('\r','').partition('=== Firmware ===\n')
    if not marker or not blocks.endswith('=== End ===\n'):
        raise ValueError('Unvollständige Übertragung oder Fehler beim Aushängen.')
    data = {}
    for name, size in SIZES.items():
        first, _, blocks = blocks.partition('\n')
        body, end, blocks = blocks.partition('END FILE\n')
        if not end or not re.fullmatch('FILE '+re.escape(name)+' [0-9a-f]{64}',first):
            raise ValueError(f'Unerwarteter Dateikopf für {name}')
        raw = base64.b64decode(''.join(body.split()),validate=True)
        if len(raw)!=size or hashlib.sha256(raw).hexdigest()!=first.split()[-1]:
            raise ValueError(f'Größe oder Prüfsumme falsch für {name}')
        data[name] = raw
    if blocks!='=== End ===\n':
        raise ValueError('Unerwartete Daten am Ende.')
    return header,data


def adb(*args,script=None):
    return subprocess.check_output(['adb','-d',*args],input=script,timeout=90).decode()


def main():
    os.umask(0o077)
    if (adb('get-state').strip()!='recovery' or
        not adb('shell','getprop','ro.product.device').strip().startswith('hero2lte') or
        adb('shell','id','-u').strip()!='0'):
        raise ValueError('Galaxy S7 Edge im Recovery mit Root-ADB erforderlich.')
    report = adb('shell','sh','-s','--','save',script=(ROOT/'wifi/inspect.sh').read_bytes())
    header,data = parse(report)
    target=ROOT/'backups'/'hero2lte-iZcfSWAS'/'wifi'
    sums=''.join(f'{hashlib.sha256(raw).hexdigest()}  {name}\n' for name,raw in data.items())
    if target.exists():
        if any((target/name).read_bytes()!=raw for name,raw in data.items()) or (target/'SHA256SUMS').read_text()!=sums:
            raise ValueError('Vorhandene Sicherung weicht ab. Nichts überschrieben.')
    else:
        with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
            stage=Path(tmp)/'wifi'
            stage.mkdir()
            for name,raw in data.items():
                (stage/name).write_bytes(raw)
            (stage/'SHA256SUMS').write_text(sums)
            stage.rename(target)
    (ROOT/'private/logs/wifi-startup.txt').write_text(header)
    print(header,end='')
    print('Vier Dateien geprüft und gesichert in',target)


if __name__=='__main__':
    try:
        main()
    except (ValueError,OSError,subprocess.SubprocessError) as err:
        raise SystemExit(f'Abbruch: {err}')
