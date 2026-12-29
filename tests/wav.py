import runpy
import struct
import tempfile
import wave
from pathlib import Path
save=runpy.run_path('host/mic-test.py')['save']
with tempfile.TemporaryDirectory() as tmp:
    folder=Path(tmp)/'out'
    prefix=b'xruns=0 restore=OK PCM\n'
    pcm=bytes(48000*4)+struct.pack('<hhhh',1000,-1000,-1000,1000)*96000
    for bad in (prefix+pcm[:-4],b'restore=FAILED ERROR\n'+pcm):
        try:
            save(bad,folder)
        except RuntimeError:
            pass
        else:
            raise AssertionError('Invalid capture accepted')
    assert not folder.exists()
    path=save(prefix+pcm,folder)
    assert path.stat().st_mode & 0o777==0o600
    with wave.open(str(path)) as f:
        assert f.getparams()[:4]==(2,2,48000,240000)
        assert f.readframes(240000)==pcm
print('WAV roundtrip PASS')
