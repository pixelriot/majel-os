"""Signed commands to the Galaxy. Works on every system."""
import struct

def package(key,nonce,action,data=b''):
    header=struct.pack('!cI',action,len(data))
    return b'!'+header+key.sign(nonce+header+data)+data
