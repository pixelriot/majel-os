from pathlib import Path
import subprocess as sp
import sys
sys.path.insert(0,str(Path.cwd()))
import lab

for app,titles in [('demo',['MAJEL','SYSTEM']),('umlaute',['GRÜSSE AUS KÖLN','SYSTEM']),('stack',['MAJEL OS','RUNTIME','NETWORK'])]:
    lab.build('apps/'+app+'.c')
    result=sp.run(['qemu-aarch64-static','build/lab-program'],input=b'TAP\n'*len(titles),
                  capture_output=True,check=True,timeout=4)
    lines=result.stdout.decode('utf-8').splitlines()
    assert [row[6:] for row in lines if row.startswith('TITLE ')]==titles+[titles[0]]
    assert lines.count('SHOW')==lines.count('CLEAR')==len(titles)+1
    for row in lines:
        if row.startswith('TEXT '):assert len(row[5:])<=25
        if row.startswith('BUTTON '):assert len(row[7:])<=20
print('ARM64 demo and stack tap cycle PASS')
