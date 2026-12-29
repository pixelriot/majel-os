"""M12: the scenarios of tests/m12_flow.h on the stage of tests/m11_flow.py.
Real service and renderer on ARM64 under QEMU, simulated clock, synthetic
speech, no device, no network.
  python3 tests/m12_flow.py [scenario ...]     frames under build/m12/flow
"""
import struct,sys
from pathlib import Path
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parent))
import m11_flow
from speech_synth import room,say,speaker,stereo

base,prepare=m11_flow.speech,m11_flow.prepare
def speech():
    rng=np.random.default_rng(12);s=speaker(rng)
    out=[base()]
    def record(rid,*parts):
        data=stereo(np.concatenate(parts),rng)
        out.append(struct.pack('<II',rid,len(data)//4)+data)
    record(5,*[say('zeig mir den ram',rng,**s) for _ in range(14)])     # no pause for more than 10 s
    late=np.concatenate([room(3.5,rng,2),say('zeig mir den ram',rng,**s)])
    for rid,noise in ((6,2),(7,40)):                                     # quiet room, louder room
        data=stereo(late,rng,noise);out.append(struct.pack('<II',rid,len(data)//4)+data)
    return b''.join(out)
def prepared(root,data):
    prepare(root,data)
    if root.name.endswith('damaged'):
        p=root/'tp-phone/stt/model-b'
        b=bytearray(p.read_bytes());b[2_000_000]^=1;p.write_bytes(b)
m11_flow.speech,m11_flow.prepare=speech,prepared
if __name__=='__main__':
    m11_flow.main(['start','damaged','feedback','trim','limit'],m11_flow.ROOT/'build/m12/flow',['-DM12_SCENARIOS='],
                  'M12 flow from touch to display')
