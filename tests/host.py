import runpy,subprocess
from pathlib import Path
s=runpy.run_path('host/boot-test.py')
g=s['main'].__globals__
original=(s['BACKUP']/'BOOT.img').read_bytes()
state={'boot':original,'writes':0}
def fake(*args,timeout=None):
    cmd=args[0]
    if cmd=='shell':
        a=args[1]
        if a.startswith('sha256sum /tmp/'):return s['digest'](state['tmp'])
        if a.startswith('dd '):
            assert 'of=/dev/block/sda5 ' in a
            state['boot']=state['tmp']
            state['writes']+=1
            return ''
        if a.startswith('rm -f /tmp/'):return ''
        return {'id -u':'0','getprop ro.product.device':'hero2ltexx','readlink -f /dev/block/platform/*/by-name/BOOT':'/dev/block/sda5','readlink -f /dev/block/platform/*/by-name/RECOVERY':'/dev/block/sda6','cat /sys/class/block/sda5/size':'81920','sha256sum /dev/block/sda6':s['RECOVERY'],'sha256sum /dev/block/sda5':s['digest'](state['boot'])}[a]
    if cmd=='get-state':return 'recovery'
    if cmd=='push':state['tmp']=Path(args[1]).read_bytes()
    elif cmd=='wait-for-recovery' and state.get('fail'):raise subprocess.TimeoutExpired(cmd,timeout)
    else:assert cmd in ('reboot','wait-for-recovery')
g['adb']=fake
g['time'].sleep=lambda t:None
main=s['main']
for status,uid,expected in [('device',None,'reboot recovery'),('sideload',None,'Sideload'),
                            ('offline',None,'offline'),('recovery','2000','2000')]:
    calls=[]
    def diagnostic(*args):
        calls.append(args)
        return status if args==('get-state',) else uid
    g['adb']=diagnostic
    try: s['check']()
    except RuntimeError as err: assert expected in str(err)
    else: raise AssertionError('unsafe ADB state accepted')
    assert calls==[('get-state',)]+([('shell','id -u')] if uid else [])
g['adb']=fake
print('ADB diagnostics PASS')
main('check')
assert state['writes']==0
main('test')
assert state['boot']==original and state['writes']==2
state['fail']=True
try:main('test')
except subprocess.TimeoutExpired:pass
assert state['boot']!=original
try:main('test')
except RuntimeError:pass
assert state['writes']==3
main('restore')
assert state['boot']==original and state['writes']==4
print('PASS')
import usb_link
state['fail']=False
usb_link.recovery_port=lambda:'mock'
def disconnected(port,dev=False):
    raise OSError('simulated disconnect')
usb_link.interact=disconnected
main('usb')
assert state['boot']==original and state['writes']==6
print('USB disconnect restore PASS')
def dev_disconnected(port,dev):
    assert dev
    raise OSError('simulated dev disconnect')
usb_link.interact=dev_disconnected
main('dev')
assert state['boot']==original and state['writes']==8
print('DEV disconnect restore PASS')
from unittest.mock import patch
fake_computer=object()
with patch('ai_console.prepare',side_effect=RuntimeError('API preflight')):
    try: main('ai')
    except RuntimeError as err: assert str(err)=='API preflight'
    else: raise AssertionError('preflight should fail')
    assert state['writes']==8
with patch('ai_console.prepare',return_value=fake_computer),patch('usb_link.interact') as interact:
    main('ai')
    interact.assert_called_once_with('mock',True,fake_computer)
    assert state['boot']==original and state['writes']==10
print('AI preflight and restore PASS')
with patch('usb_link.interact') as interact:
    main('wifi')
    interact.assert_called_once_with('mock',wifi='wifi')
    assert state['boot']==original and state['writes']==12
print('Wi-Fi boot and restore PASS')
with patch('usb_link.interact') as interact:
    main('scan')
    interact.assert_called_once_with('mock',wifi='scan')
    assert state['boot']==original and state['writes']==14
print('Wi-Fi scan boot and restore PASS')
with patch('wifi_join.prompt',side_effect=RuntimeError('cancelled')):
    try: main('join')
    except RuntimeError as err: assert str(err)=='cancelled'
    else: raise AssertionError('cancelled credentials')
    assert state['writes']==14
packet=bytearray(b'fixture')
with patch('wifi_join.prompt',return_value=packet),patch('usb_link.interact',side_effect=OSError('disconnected')):
    main('join')
    assert not any(packet) and state['boot']==original and state['writes']==16
print('WPA2 cancellation and restore PASS')
packet=bytearray(b'\nJOIN fixture\n')
def fake_link(port,join):
    assert join.startswith(b'\nLINK ') and join[38:]==b' fixture\n'
with patch('wifi_join.prompt',return_value=packet),patch('usb_link.interact',side_effect=fake_link):
    main('link')
    assert not any(packet) and state['boot']==original and state['writes']==18
print('UDP link boot and restore PASS')
packet=bytearray(b'\nJOIN fixture\n')
def fake_screen(port,join):
    assert join.startswith(b'\nVIEW ') and join[38:]==b' fixture\n'
with patch('wifi_join.prompt',return_value=packet),patch('usb_link.interact',side_effect=fake_screen):
    main('screen')
    assert not any(packet) and state['boot']==original and state['writes']==20
print('TLS screen boot and restore PASS')
packet=bytearray(b'\nJOIN fixture\n')
with patch('wifi_join.prompt',return_value=packet),patch('usb_link.interact') as interact:
    main('touch')
    interact.assert_called_once_with('mock',join=packet,interactive=True)
    assert not any(packet) and state['boot']==original and state['writes']==22
print('TLS touch boot and restore PASS')
packet=bytearray(b'\nJOIN fixture\n')
def fake_internet(port,join):
    assert join==b'\nINET fixture\n'
with patch('wifi_join.prompt',return_value=packet),patch('usb_link.interact',side_effect=fake_internet):
    main('internet')
    assert not any(packet) and state['boot']==original and state['writes']==24
print('Internet boot and restore PASS')
packet=bytearray(b'\nJOIN fixture\n')
def fake_https(port,join):
    assert join==b'\nHTPS fixture\n'
with patch('wifi_join.prompt',return_value=packet),patch('usb_link.interact',side_effect=fake_https):
    main('https')
    assert not any(packet) and state['boot']==original and state['writes']==26
print('HTTPS boot and restore PASS')
if (s['ROOT']/'build/hero2lte-lab.img').exists():
    import lab
    from unittest.mock import Mock
    key=Mock()
    key.public_key.return_value.public_bytes_raw.return_value=bytes(map(int,(s['ROOT']/'build/lab-key.inc').read_text().split(',')))
    with patch.object(lab,'signing_key',return_value=key):
        main('install-lab')
        assert state['writes']==27 and state['boot']!=original
        main('install-lab')
        assert state['writes']==27
        main('restore')
        assert state['writes']==28 and state['boot']==original
        for version in ('1.8','1.9','2.0','2.1','2.2','2.3','2.4','2.5','2.6','2.7','2.8','2.9','2.10','2.11','2.12','2.13','2.14','2.15','2.16','2.17','2.18','2.19','2.20','2.21','2.22','2.23','2.24','2.25','2.26','2.27','2.28','2.29','2.30','2.31','2.32','2.33','2.34','2.35','2.36','2.37','2.38'):
            previous=s['BACKUP']/f'lab-{version}/build/hero2lte-lab.img'
            if not previous.exists():continue
            state['boot']=previous.read_bytes().ljust(s['SIZE'],b'\0')
            assert s['digest'](state['boot'])==s['LAB_'+version.replace('.','')+'_PADDED']
            before=state['writes']
            main('install-lab')
            assert state['writes']==before+1 and state['boot'].startswith((s['ROOT']/'build/hero2lte-lab.img').read_bytes())
        state['boot']=bytes(s['SIZE'])
        before=state['writes']
        try:main('install-lab')
        except RuntimeError as err:assert str(err)=='Unbekannter BOOT-Inhalt'
        else:raise AssertionError()
        assert state['writes']==before
    print('Lab install, reboot without rewrite and restore PASS')
if (s['ROOT']/'build/hero2lte-lab-app.img').exists():
    main('check-lab-app')
    with patch.object(lab,'signing_key',return_value=key):
        before=state['writes']
        for invalid in (bytes(s['SIZE']),original):
            state['boot']=invalid
            try:main('install-lab-app')
            except RuntimeError as err:assert str(err)=='Unbekannter BOOT-Inhalt'
            else:raise AssertionError()
        assert state['writes']==before
        state['boot']=s['lab_image']()
        main('install-lab-app')
        main('install-lab-app')
        assert state['writes']==before+1 and state['boot']==s['lab_image'](True)
        main('install-lab')
        assert state['writes']==before+2 and state['boot']==s['lab_image']()
    print('M18 test install, repeat and return to 2.39 PASS')
if (s['ROOT']/'build/hero2lte-lab-m19.img').exists():
    main('check-m19')
    with patch.object(lab,'signing_key',return_value=key):
        before=state['writes']
        for invalid in (bytes(s['SIZE']),original):
            state['boot']=invalid
            try:main('install-m19')
            except RuntimeError as err:assert str(err)=='Unbekannter BOOT-Inhalt'
            else:raise AssertionError()
        state['boot']=s['lab_image'](True)
        for k in ('LAB','LAB_APP','LAB_M19','LAB_KEY_ID'):
            with patch.dict(g,{k:'invalid'}):
                try:main('install-m19')
                except RuntimeError:pass
                else:raise AssertionError(k)
        assert state['writes']==before
        for mode,expected,count in [
                ('install-m19',dict(m19=True),1),('install-m19',dict(m19=True),1),
                ('install-lab-app',dict(app=True),2),('install-m19',dict(m19=True),3),
                ('install-lab',{},4),('install-m19',dict(m19=True),5)]:
            main(mode)
            assert state['writes']==before+count and state['boot']==s['lab_image'](**expected)
        main('restore')
        assert state['writes']==before+6 and state['boot']==original
    print('M19 install, repeat, invalid hashes, rollback M18, 2.39 and original PASS')
if (s['ROOT']/'build/hero2lte-lab-m20.img').exists():
    with patch.object(lab,'signing_key',return_value=key):
        before=state['writes']
        with patch.dict(g,{'adb':Mock(side_effect=AssertionError('unexpected ADB'))}):
            main('check-m20')
        for invalid in (bytes(s['SIZE']),original,s['lab_image'](),s['lab_image'](True)):
            state['boot']=invalid
            try:main('install-m20')
            except RuntimeError as err:assert str(err)=='Unbekannter BOOT-Inhalt'
            else:raise AssertionError()
        state['boot']=s['lab_image'](m19=True)
        for k in ('LAB','LAB_APP','LAB_M19','LAB_M20','LAB_KEY_ID'):
            with patch.dict(g,{k:'invalid'}):
                try:main('install-m20')
                except RuntimeError:pass
                else:raise AssertionError(k)
        assert state['writes']==before
        main('install-m20')
        main('install-m20')
        assert state['writes']==before+1 and state['boot']==s['lab_image'](m20=True)
        main('install-m19')
        assert state['writes']==before+2 and state['boot']==s['lab_image'](m19=True)
    print('M20 offline check, invalid hashes, install, repeat, rollback M19 PASS')
if (s['ROOT']/'build/hero2lte-lab-m21.img').exists():
    with patch.object(lab,'signing_key',return_value=key):
        before=state['writes']
        with patch.dict(g,{'adb':Mock(side_effect=AssertionError('unexpected ADB'))}):
            main('check-m21')
        for invalid in (bytes(s['SIZE']),original,s['lab_image'](),s['lab_image'](True),s['lab_image'](m19=True)):
            state['boot']=invalid
            try:main('install-m21')
            except RuntimeError as err:assert str(err)=='Unbekannter BOOT-Inhalt'
            else:raise AssertionError()
        state['boot']=s['lab_image'](m20=True)
        for k in ('LAB','LAB_APP','LAB_M19','LAB_M20','LAB_M21','LAB_KEY_ID'):
            with patch.dict(g,{k:'invalid'}):
                try:main('install-m21')
                except RuntimeError:pass
                else:raise AssertionError(k)
        assert state['writes']==before
        main('install-m21')
        main('install-m21')
        assert state['writes']==before+1 and state['boot']==s['lab_image'](m21=True)
        main('install-m20')
        main('install-m20')
        assert state['writes']==before+2 and state['boot']==s['lab_image'](m20=True)
    print('M21 offline check, invalid hashes, install, repeat, rollback M20 PASS')
if (s['ROOT']/'build/hero2lte-lab-m22.img').exists():
    with patch.object(lab,'signing_key',return_value=key):
        before=state['writes']
        with patch.dict(g,{'adb':Mock(side_effect=AssertionError('unexpected ADB'))}):
            main('check-m22')
        for invalid in (bytes(s['SIZE']),original,s['lab_image'](),s['lab_image'](True),s['lab_image'](m19=True),s['lab_image'](m20=True)):
            state['boot']=invalid
            try:main('install-m22')
            except RuntimeError as err:assert str(err)=='Unbekannter BOOT-Inhalt'
            else:raise AssertionError()
        state['boot']=s['lab_image'](m21=True)
        for k in ('LAB','LAB_APP','LAB_M19','LAB_M20','LAB_M21','LAB_M22','LAB_KEY_ID'):
            with patch.dict(g,{k:'invalid'}):
                try:main('install-m22')
                except RuntimeError:pass
                else:raise AssertionError(k)
        assert state['writes']==before
        main('install-m22')
        main('install-m22')
        assert state['writes']==before+1 and state['boot']==s['lab_image'](m22=True)
        main('install-m21')
        main('install-m21')
        assert state['writes']==before+2 and state['boot']==s['lab_image'](m21=True)
    print('M22 offline check, invalid hashes, install, repeat, rollback M21 PASS')
