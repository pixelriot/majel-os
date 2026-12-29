"""Run recovery shell code against disposable fixtures, without adb or mounts."""
from pathlib import Path
import tempfile
import subprocess
import os

source=Path('wifi/inspect.sh').read_text()
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    for folder in ('sys/class/block/sda14','sys/class/net/wlan0','dev/block/platform/soc/by-name','tmp','proc/self','bin'):
        (root/folder).mkdir(parents=True,exist_ok=True)
    (root/'dev/block/sda14').touch()
    (root/'dev/block/platform/soc/by-name/SYSTEM').symlink_to(root/'dev/block/sda14')
    (root/'sys/class/block/sda14/dev').write_text('8:14\n')
    (root/'sys/class/net/wlan0/operstate').write_text('down\n')
    info=root/'proc/self/mountinfo'
    info.write_text('')
    log=root/'log'
    def tool(name,body):
        path=root/'bin'/name
        path.write_text('#!/bin/sh\nset -eu\n'+body)
        path.chmod(0o700)
    tool('dmesg',"echo 'dhd BCM4359 secret-address'")
    tool('mount','''echo "$@" >> "$ROOT/log"
[ "$5" = "$ROOT/dev/block/sda14" ]
[ "$4" = ro,noload,nosuid,nodev,noexec ]
[ "$FAIL" = 0 ] || exit 1
mkdir -p "$6/system/vendor/etc/wifi"
echo private > "$6/system/vendor/etc/wifi/nvram_net.txt"
echo secret > "$6/system/vendor/etc/wifi/wpa_supplicant.conf"
''')
    tool('umount','''echo "unmount $1" >> "$ROOT/log"
case "$1" in "$ROOT"/tmp/tp-wifi.*) rm -r "$1/system";; *) exit 1;; esac
''')
    script=source.replace('! -b "$system"','! -f "$system"')
    for prefix in ('/sys/','/dev/block/','/proc/self/','/tmp/tp-wifi.'):
        script=script.replace(prefix,tmp+prefix)
    script=script.replace('in /system|','in '+tmp+'/system|')
    def run(fail='0',args=()):
        return subprocess.run(['sh','-s','--',*args],input=script,text=True,capture_output=True,
            env=dict(ROOT=tmp,FAIL=fail,PATH=tmp+'/bin:'+os.defpath))
    result=run()
    assert result.returncode==0,result
    assert 'nvram_net.txt 8 bytes' in result.stdout and 'BCM4359' in result.stdout
    assert 'secret' not in result.stdout and 'private' not in result.stdout and 'supplicant.conf' not in result.stdout
    assert 'unmount' in log.read_text() and not list((root/'tmp').iterdir())
    assert run('1').returncode and not list((root/'tmp').iterdir())
    log.unlink()
    info.write_text(f'42 23 8:14 / {tmp}/system ro - ext4 /dev/block/sda14 ro\n')
    assert run().returncode==0 and not log.exists()
    info.write_text('42 23 8:14 / /unexpected ro - ext4 /dev/block/sda14 ro\n')
    assert run().returncode!=0 and not log.exists()
    print('Wi-Fi recovery probe PASS')
    info.write_text(f'42 23 8:14 / {tmp}/system ro - ext4 /dev/block/sda14 ro\n')
    camera=root/'system/system/vendor/firmware'
    camera.mkdir(parents=True)
    (camera/'fimc_is_fw2_2l1.bin').write_text('private')
    (camera/'setfile_4e6.bin').write_text('private')
    (camera/'other.bin').write_text('private')
    result=run(args=('camera',))
    assert result.returncode==0 and 'fimc_is_fw2_2l1.bin 7 bytes' in result.stdout and 'setfile_4e6.bin 7 bytes' in result.stdout,result
    assert 'private' not in result.stdout and 'other.bin' not in result.stdout and result.stdout.endswith('=== End ===\n')
    print('Camera firmware list PASS')

    import runpy
    save=runpy.run_path('host/save-wifi.py')
    info.write_text(f'42 23 8:14 / {tmp}/system ro - ext4 /dev/block/sda14 ro\n')
    folder=root/'system/system/vendor/etc/wifi'
    folder.mkdir(parents=True)
    for name,size in save['SIZES'].items():
        (folder/name).write_bytes(bytes(size))
    result=run(args=('save',))
    assert result.returncode==0,result.stderr
    header,files=save['parse'](result.stdout)
    assert set(files)==set(save['SIZES']) and 'FILE ' not in header
    for damaged in (result.stdout[:-10],result.stdout.replace('AAAA','BBBB',1)):
        try: save['parse'](damaged)
        except ValueError: pass
        else: raise AssertionError('bad firmware accepted')
    f=folder/'nvram.txt_c0_plus'
    f.unlink()
    f.symlink_to(folder/'nvram.txt_murata_c0_plus')
    assert run(args=('save',)).returncode!=0
    print('Wi-Fi firmware export PASS')
