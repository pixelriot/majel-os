#!/usr/bin/env python3
"""Build a device-specific developer image. The signing key stays on this host."""
from pathlib import Path
import os,subprocess
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

root=Path(__file__).resolve().parents[1]
os.chdir(root)
backup=Path('backups/hero2lte-iZcfSWAS')
key=backup/'lab.key'
if not key.exists():
    with os.fdopen(os.open(key,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600),'wb') as f:
        f.write(Ed25519PrivateKey.generate().private_bytes_raw())
pub=Ed25519PrivateKey.from_private_bytes(key.read_bytes()).public_key().public_bytes_raw()
Path('build/lab-key.inc').write_text(','.join(str(b) for b in pub)+'\n')
subprocess.run(['python3','boot/build.py',backup,'--lab'],check=True)
