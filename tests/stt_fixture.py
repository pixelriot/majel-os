"""Stand-in for the local speech worker in the M09 service tests.

The service copies this file as 'engine' into RAM after the pinned SHA-256
matched and runs that copy. It checks what the worker receives (argv, empty
environment, only stdin/stdout/stderr, the WAV, the RAM model) and answers
like stt/worker.c. Control files in the working directory select the case.
"""
import hashlib,os,sys,time
from pathlib import Path

args=sys.argv
# M11: Parakeet runs from its own directory with its own model.
which={'run-stt-b/model':'-b','run-stt-c/model':'-c'}.get(args[1],'')
# M12: only Parakeet may get another number of threads, and only these.
assert args[1]=='run-stt'+which+'/model' and len(args)==3,args
assert args[2] in (('2','4','6') if which=='-b' else ('4',)),args
assert not {k for k in os.environ if k not in ('LC_CTYPE',)},dict(os.environ)
assert sorted(int(f) for f in os.listdir('/proc/self/fd'))[:3]==[0,1,2]
assert len(os.listdir('/proc/self/fd'))<=4      # 0,1,2 and the listing itself
model=Path(args[1]).read_bytes()
assert hashlib.sha256(model).hexdigest()==Path('expected-model'+which).read_text().strip()
data=sys.stdin.buffer.read()
assert data[:4]==b'RIFF' and 46<=len(data)<=320044,len(data)
with open('locals','ab') as out:out.write(b'+')
with open('engines','a') as out:out.write({'-b':'B','-c':'C'}.get(which,'W'))
with open('threads','a') as out:out.write(args[2])
mode=Path('stt-mode').read_text().strip() if Path('stt-mode').exists() else 'ok'
said=Path('stt-say').read_text() if Path('stt-say').exists() else 'Grüße aus Köln'
if mode=='fail23':sys.exit(23)
if mode=='fail27':sys.exit(27)          # incomplete text: the real worker prints nothing
if mode=='crash':os.kill(os.getpid(),9)
if not said.strip() or mode=='empty':sys.exit(25)
shown=''.join(c if c=='ß' else c.upper() for c in said)
shown=''.join(c if c.isascii() and (c.isalnum() or c in '+./%-,?!:') or c in 'ÄÖÜß' else ' ' for c in shown)
out=sys.stdout
out.write('STT TIME 12 345\n')
out.write('AI HEARD '+' '.join(said.split())+'\n')
out.write('AI TEXT '+(' '.join(shown.split()) if mode!='garbage' else 'bad\x7f text')+'\n')
out.flush()
if mode=='slow':time.sleep(3)           # longer than the footer waits with its seconds
if mode=='late':
    Path('stt-waiting').touch()
    time.sleep(20)
if mode=='error-exit':sys.exit(1)
sys.exit(0)
