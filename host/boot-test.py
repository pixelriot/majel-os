#!/usr/bin/env python3
"""Single hero2lte boot test. Only BOOT is written. Keep recovery available."""
import argparse, hashlib, subprocess, sys, tempfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(1,str(ROOT))          # lab.py
BACKUP = ROOT/'backups/hero2lte-iZcfSWAS'
BOOT = 'ca159166dc09bfaaf6b91ae1a0264c54fbde66628bd9360a071f807a5e78e4b6'
RECOVERY = '4cb506ffa1a845d70b637453f64c92fe3bd71adc5a56277064a16488337dedbb'
TEST = '5ddc41c71092c86c058d2ca18d832e1bdce064c2d3e06bb1518dc78bfd739e9d'
WIFI = 'e98683765525888b50957d7a79544a35269a23510c75cf32faa36c0578c2debb'
JOIN = 'a602445705f62b6b33cccb7cfb8f7c78deea434a971cbd419245b0f04628dac4'
SCREEN = '05806bb4ab0a9c24ff9a75c6ff864d89234b4252f8bdd176be7dbd09b7ebe95d'
INTERNET = '07dd51c755f9dbe4f14d718e87e42f151255072019847efa21e60e27ef2cdec1'
HTTPS = 'eb236e39f8361c105a545e8ee47043afc29d1b08ededf300c11a49fb09301466'
LAB_18_PADDED = 'fb6481252805fe16da7b67cb875ddea69d887fcc3d77605730b920ddf8d2db36'
LAB_19_PADDED = '783ef2daab3f287a765135071129405c3258f1706954ecdc8db37d2d02f6a5b7'
LAB_20_PADDED = '7a8c36e5b6d5d3118f85debd324e57dc306d03f31f758387a27a5e235e865ebb'
LAB_21_PADDED = 'f67b4b73ffad730820ca554ecea66c367d05b7069901b66d4f0695001dabc3a8'
LAB_22_PADDED = '658ed919f93b95187665f90be8e31fb8d1c9e00a73d1861c18aa260a48b31509'
LAB_23_PADDED = 'c9553162159b83e633ba68f8478c14640e7750bdbbc8811b3fbd5213f7dad9b9'
LAB_24_PADDED = 'c7f79d40424db4bb996ccc4e4c262eba8b0a5775ab2bf8eb0e237317fb23a57a'
LAB_25_PADDED = '1a4f23d2781309e31119eb530b89ccbabf1093ad566bcb2023eb4d157dfceb76'
LAB_26_PADDED = 'd2d0a4b62291f89f7ab33864791925c052b818ceeae77ef416b5a408456a6135'
LAB_27_PADDED = '8bbe7a23abf9e40f7d7057275eb969b2a438f0521b970ec05e7a076f894b490b'
LAB_28_PADDED = '3b9a0a1cedcabe3aa03a13848cb1ff2e82d09f23d73df0c6727ad328b418fba4'
LAB_29_PADDED = '0147140e49ff49b34880145106ef76e4061d3484d958b3e283e0b9fb81827c15'
LAB_210_PADDED = 'b33b7c9f48c74ba1daeaa83274cdccd9ce5e48868f6a2f363d80a7428cadf4bd'
LAB_211_PADDED = 'ec281b756b12c960dc0af1289c9d1c57de49952688bfbdf89f942830f0bd7e0c'
LAB_212_PADDED = 'bf097dc0085699e59480a14f326afd7d7f1b3fad22d510cc4c8571e2ac57afa0'
LAB_213_PADDED = '2859c528d2bd7c9d433dd67d354cf1af9acd8b629e9497033cc744691e6df009'
LAB_214_PADDED = 'dcb9e1ef333cd0cf6dec5161f7172700b1f6a01e592fe147611f69ef2ca30b78'
LAB_215_PADDED = '90294d4d8da097232cc71bbe99f4ab841467a0571d585c15f38d3e07de5c9590'
LAB_216_PADDED = '2510e8b9114b28e8da0cbee6e98ff8e6e9b7bb7ff427f13610acae58764403bc'
LAB_217_PADDED = '16c10aeb41fef9c3c89ca74b8bd3acdd196813830e06315a2930cfd9f9a75f7e'
LAB_218_PADDED = '30f77fadd8c17dfe49f99fb808c4bebceed6c1b48b3dfa7ef136f6b1e32d61b4'
LAB_219_PADDED = '1e2781d481b6512ab14bfd8866a9ffc6191d23c83cf49f86149d746bd24413ac'
LAB_220_PADDED = '0298b2bafa5eb193769fe3b585a9786e63cbe3f932770b5c20017375ff5d7700'
LAB_221_PADDED = 'e3ae0d6333f5caf944aad83943f4061d9b5a5d8512a35e205e94fcdf6047514e'
LAB_222_PADDED = '17bc9b0e767d9e64fdb49621004ee76eaf6f7ea34bc01d38a76e6691be8eaa89'
LAB_223_PADDED = '74dd3ad4f2bcecd8fcbdf149c5749e4ced0b5e7810dc9d8c9fd9d7904d4357b0'
LAB_224_PADDED = '04b72b74a53d9b1d31b546c490645469169a8526aad411712ba8da6e7d35804f'
LAB_225_PADDED = '002a0564c4ad899cce1ea1c981e470559f6b050f119c1e47f5188744c79ff8de'
LAB_226_PADDED = '7f6e43025b5be24cea82de10870ed352900d6c3cd2ec7b6af2684cbffb53ac11'
LAB_227_PADDED = 'e18d346409317cf12bfee1908fd271990614dd5383665c11f0d140f599877bd9'
LAB_228_PADDED = '4a65459b30fed46e0d1a26c887046afcc780fb20687985d7b6403f6f04a68384'
LAB_229_PADDED = '3903e0a28d109cea224519c4e1e3f38f4c53c70914de835d8d6674b46e02a499'
LAB_230_PADDED = '26776476578354306e0c06e2df814ebb199234294c259d68a88af343a9c5b223'
LAB_231_PADDED = 'cc8330b339c035dc1318b895b36a78a0a61ac8fc0cf0e6c7849aac919c8adcd0'
LAB_232_PADDED = 'bd597ce2b368258455325e87d19f59e0e26f8915efea774ae894cc592e4e4620'
LAB_233_PADDED = '1fd8d971e0d59d2a4cd5713609ca19fe4a723a315ea5aac5638d011161a776e2'
LAB_234_PADDED = '67581ff70e12870887f9cedd4795e57ac8e43e775d202405cac9d5e009dad82b'
LAB_235_PADDED = '4d9facce0a1b5e5e834d251db71503b68056f53f36627c39c95e3eb3af05d580'
LAB_236_PADDED = 'c37f75954eb2fd0879c27a8c00d4fc9a0b54146ff3b36b11f3c0ee4508b5d730'
LAB_237_PADDED = 'cd3bedb649c4696e6a3d081ed8f63d6e4a6bec132782301fda812f45516a00ca'
LAB_238_PADDED = 'd92f8423ae0ea2ea56590f90b5290caf1b5e87d201ae284bb2df1ce14a0e0c5e'
LAB = '927b1e5232dd24effbb5e5f149a25de6546e7b603d955297c28fec5f3ac610d6'
LAB_APP = '0256fc39004d717e564be577cd72ace83d48285e9db853363b0716a6aeb6d3f7'
LAB_M22 = 'd4b7629a7eeece9805a918530078ed53b3fb7ec96287a4e39bccf99e2dae2a91'
LAB_M21 = '1c13c692ad1308311df4122d52cb55df0a9bc16903bb5055bd01b0d2b592e204'
LAB_M20 = '23fb2af42baa44abb8453f7f3983b8bb4b0b1cf947fc116e8f487c685fc328eb'
LAB_M19 = '250ad16c85428d45f1e9113dd08ed5aa06d33a32bf148e6d913a95a27eb62e0c'
LAB_KEY_ID = 'ec3c8fae920a7e160ddfb6c75aa5664ab48c3da3b39d817605fdc82033c7f56c'
SIZE = 40960*1024

def require(condition, msg):
    if not condition:
        raise RuntimeError(msg)

def digest(data):
    return hashlib.sha256(data).hexdigest()

def adb(*args, timeout=90):
    import os
    env=os.environ.copy()
    env.pop('OPENAI_API_KEY',None)
    return subprocess.check_output(['adb','-d',*args], text=True, timeout=timeout, env=env).strip()

def shell(command):
    return adb('shell',command)

def remote_hash(path):
    return shell('sha256sum '+path).partition(' ')[0]

def check():
    state=adb('get-state')
    if state=='device':
        raise RuntimeError('ADB meldet „device“. Galaxy mit adb -d reboot recovery ins Recovery starten und im Hauptmenü bleiben.')
    if state=='sideload':
        raise RuntimeError('ADB-Sideload aktiv. Im Recovery zurück ins Hauptmenü wechseln.')
    require(state=='recovery',f'ADB-Status {state!r}. Recovery-Hauptmenü erforderlich.')
    uid=shell('id -u')
    require(uid=='0',f'Recovery erkannt, aber ADB-Shell hat UID {uid!r}. Root (UID 0) erforderlich.')
    require(shell('getprop ro.product.device') in ('hero2lte','hero2ltexx'),'Gerät stimmt nicht')
    for name,node in [('BOOT','sda5'),('RECOVERY','sda6')]:
        require(shell('readlink -f /dev/block/platform/*/by-name/'+name)=='/dev/block/'+node,name+' abweichend')
    require(shell('cat /sys/class/block/sda5/size')==str(SIZE//512),'BOOT-Größe abweichend')
    require(remote_hash('/dev/block/sda6')==RECOVERY,'Recovery weicht von Sicherung ab')
    return remote_hash('/dev/block/sda5')

boot_write_started=False

def write_boot(data,expected):
    global boot_write_started
    require(len(data)==SIZE,'Falsche Größe')
    with tempfile.TemporaryDirectory() as tmp:
        image=Path(tmp)/'boot.img'
        image.write_bytes(data)
        path='/tmp/tp-'+digest(data)+'.img'
        adb('push',str(image),path)
        try:
            require(remote_hash(path)==digest(data),'Übertragung fehlerhaft')
            require(check()==expected,'BOOT wurde zwischenzeitlich verändert')
            print('Schreibe BOOT. USB angeschlossen lassen.',flush=True)
            boot_write_started=True
            shell('dd if='+path+' of=/dev/block/sda5 bs=1048576 count=40 && sync')
            require(remote_hash('/dev/block/sda5')==digest(data),'BOOT-Prüfsumme falsch')
        finally:
            shell('rm -f '+path)
    print('BOOT nach dem Schreiben geprüft.',flush=True)

def lab_image(app=False, *, m19=False, m20=False, m21=False, m22=False):
    if m22:
        name,expected='hero2lte-lab-m22.img',LAB_M22
    elif m21:
        name,expected='hero2lte-lab-m21.img',LAB_M21
    elif m20:
        name,expected='hero2lte-lab-m20.img',LAB_M20
    elif m19:
        name,expected='hero2lte-lab-m19.img',LAB_M19
    elif app:
        name,expected='hero2lte-lab-app.img',LAB_APP
    else:
        name,expected='hero2lte-lab.img',LAB
    raw=(ROOT/'build'/name).read_bytes()
    require(len(raw)<=SIZE and digest(raw)==expected,f'{name} abweichend')
    return raw.ljust(SIZE,b'\0')

def main(mode):
    original=(BACKUP/'BOOT.img').read_bytes()
    require(len(original)==SIZE and digest(original)==BOOT and
            digest((BACKUP/'RECOVERY.img').read_bytes())==RECOVERY,'Sicherung ungültig')
    if mode in ('check-m19','check-m20','check-m21','check-m22'):
        lab_image()
        lab_image(True)
        lab_image(m19=True)
        if mode!='check-m19':
            lab_image(m20=True)
            if mode=='check-m22':
                lab_image(m21=True)
                lab_image(m22=True)
                print('Sicherungen, M22 und Rückwege zu M21, M20, M19, M18 und 2.39 lokal geprüft. Kein Gerätezugriff.')
                return
            if mode=='check-m21':
                lab_image(m21=True)
                print('Sicherungen, M21 und Rückwege zu M20, M19, M18 und 2.39 lokal geprüft. Kein Gerätezugriff.')
                return
            print('Sicherungen, M20 und Rückwege zu M19, M18 und 2.39 lokal geprüft. Kein Gerätezugriff.')
            return
        print('Sicherungen, M19 und Rückwege zu M18 und 2.39 lokal geprüft. Kein Gerätezugriff.')
        return
    if mode=='check-lab-app':
        lab_image()
        lab_image(True)
        print('Sicherungen, M18-Testimage und Rückweg zu 2.39 lokal geprüft. Kein Gerätezugriff.')
        return
    current=check()
    if mode=='restore':
        if current!=BOOT:
            write_boot(original,current)
        print('Original-BOOT bestätigt. Recovery bleibt geöffnet.')
        return
    if mode in ('install-lab','install-lab-app','install-m19','install-m20','install-m21','install-m22'):
        import lab
        stable=lab_image()
        trial=mode!='install-lab'
        if trial:
            m18=lab_image(True)
            data=m18
            if mode in ('install-m19','install-m20','install-m21','install-m22'):
                m19=lab_image(m19=True)
                data=m19 if mode=='install-m19' else lab_image(m20=True)
                if mode in ('install-m21','install-m22'):
                    m20,data=data,lab_image(m21=True)
                if mode=='install-m22':
                    m21,data=data,lab_image(m22=True)
        else:
            data=stable
        require(digest(lab.signing_key().public_key().public_bytes_raw())==LAB_KEY_ID,'Falscher Lab-Schlüssel')
        known=(BOOT,LAB_18_PADDED,LAB_19_PADDED,LAB_20_PADDED,LAB_21_PADDED,LAB_22_PADDED,LAB_23_PADDED,LAB_24_PADDED,LAB_25_PADDED,LAB_26_PADDED,LAB_27_PADDED,LAB_28_PADDED,LAB_29_PADDED,LAB_210_PADDED,LAB_211_PADDED,LAB_212_PADDED,LAB_213_PADDED,LAB_214_PADDED,LAB_215_PADDED,LAB_216_PADDED,LAB_217_PADDED,LAB_218_PADDED,LAB_219_PADDED,LAB_220_PADDED,LAB_221_PADDED,LAB_222_PADDED,LAB_223_PADDED,LAB_224_PADDED,LAB_225_PADDED,LAB_226_PADDED,LAB_227_PADDED,LAB_228_PADDED,LAB_229_PADDED,LAB_230_PADDED,LAB_231_PADDED,LAB_232_PADDED,LAB_233_PADDED,LAB_234_PADDED,LAB_235_PADDED,LAB_236_PADDED,LAB_237_PADDED,LAB_238_PADDED,digest(data))
        if trial:
            known=(digest(stable),digest(m18),digest(data))
        elif current not in known and (ROOT/'build/hero2lte-lab-app.img').exists():
            known+=(digest(lab_image(True)),)
        if mode=='install-m22':
            known=(digest(m21),digest(data))
        elif mode=='install-m21':
            known=(digest(m20),digest(data))
            if current not in known and (ROOT/'build/hero2lte-lab-m22.img').exists():
                known+=(digest(lab_image(m22=True)),)
        elif mode=='install-m20':
            known=(digest(m19),digest(data))
            if current not in known and (ROOT/'build/hero2lte-lab-m21.img').exists():
                known+=(digest(lab_image(m21=True)),)
        elif current not in known and (ROOT/'build/hero2lte-lab-m19.img').exists():
            known+=(digest(lab_image(m19=True)),)
        if mode=='install-m19' and current not in known and (ROOT/'build/hero2lte-lab-m20.img').exists():
            known+=(digest(lab_image(m20=True)),)
        require(current in known,'Unbekannter BOOT-Inhalt')
        if current!=digest(data):
            print('Dauerhafte Installation auf BOOT. RECOVERY bleibt unverändert.',flush=True)
            write_boot(data,current)
        print('Lab-BOOT bestätigt. Beide Lautstärketasten 2 Sekunden halten für Recovery.',flush=True)
        adb('reboot')
        return
    require(current==BOOT,'Original-BOOT nicht aktiv')
    if mode=='https':
        image,expected='hero2lte-https.img',HTTPS
    elif mode=='internet':
        image,expected='hero2lte-internet.img',INTERNET
    elif mode in ('screen','touch'):
        image,expected='hero2lte-screen.img',SCREEN
    elif mode in ('join','link'):
        image,expected='hero2lte-wpa.img',JOIN
    elif mode in ('wifi','scan'):
        image,expected='hero2lte-wifi.img',WIFI
    else:
        image,expected='hero2lte-ram.img',TEST
    raw=(ROOT/'build'/image).read_bytes()
    require(digest(raw)==expected and len(raw)<=SIZE,'Testimage abweichend')
    trial=raw.ljust(SIZE,b'\0')
    print('Sicherungen, Gerät, Partitionen und Image geprüft.',flush=True)
    if mode=='check':
        return
    if mode in ('usb','dev','ai','wifi','scan','join','link','screen','touch','internet','https'):
        import usb_link
        if mode in ('dev','ai'):
            import dev_console
        port=usb_link.recovery_port()
    if mode=='ai':
        import ai_console
        computer=ai_console.prepare()
    if mode in ('join','link','screen','touch','internet','https'):
        import wifi_join
        packet=wifi_join.prompt()
        if mode=='https':
            packet[1:5]=b'HTPS'
        elif mode=='internet':
            packet[1:5]=b'INET'
        elif mode=='link':
            wifi_join.enable_link(packet)
        elif mode in ('screen','touch'):
            import wifi_screen
            wifi_screen.enable(packet)
    write_boot(trial,BOOT)
    if mode=='https':
        print('HTTPS ohne API-Key. HTTP 401 ist erwartet. USB bis zur Rücksicherung angeschlossen lassen.',flush=True)
    elif mode=='internet':
        print('Internettest mit DNS und TCP zu api.openai.com auf Port 443. USB bis zur Rücksicherung angeschlossen lassen.',flush=True)
    elif mode=='touch':
        print('WLAN-Touchtest. Bei TAP TO START und danach pro Ansicht einmal tippen (je 12 Sekunden). USB bis zur Rücksicherung angeschlossen lassen.',flush=True)
    elif mode=='screen':
        print('WLAN-Anzeige über TLS. Auf HELLO GALAXY achten. USB bis zur Rücksicherung angeschlossen lassen.',flush=True)
    elif mode in ('join','link'):
        print('WPA2, DHCP und UDP-Test.' if mode=='link' else 'WPA2 und DHCP.', 'USB bis zur Rücksicherung angeschlossen lassen.',flush=True)
    elif mode=='scan':
        print('Ein WLAN-Scan ohne Anmeldung. USB bis zur Rücksicherung angeschlossen lassen.',flush=True)
    elif mode=='wifi':
        print('WLAN-Test. wlan0 kurz ein- und ausschalten. USB bis zur Rücksicherung angeschlossen lassen.',flush=True)
    elif mode in ('dev','ai'):
        print('Entwicklungsmodus. Bis zu 10 Minuten. /exit oder beide Lautstärketasten 2 Sekunden halten.',flush=True)
    else:
        print('Teststart. 60 Sekunden Konsole. Lauter zeigt CPU, Leiser die Übersicht, Tippen wechselt die Ansicht. Warte auf Recovery ...',flush=True)
    adb('reboot')
    if mode in ('usb','dev','ai','wifi','scan','join','link','screen','touch','internet','https'):
        try:
            if mode in ('join','link','screen','touch','internet','https'):
                try:
                    if mode=='touch':
                        usb_link.interact(port,join=packet,interactive=True)
                    else:
                        usb_link.interact(port,join=packet)
                finally:
                    wifi_join.wipe(packet)
            elif mode in ('wifi','scan'):
                usb_link.interact(port,wifi=mode)
            elif mode=='ai':
                usb_link.interact(port,True,computer)
            else:
                usb_link.interact(port,mode=='dev')
        except (Exception, KeyboardInterrupt) as exc:
            print('USB-Dialog beendet:',exc)
        print('Warte auf Recovery zur Rücksicherung.',flush=True)
    else:
        time.sleep(8)
    adb('wait-for-recovery',timeout=690 if mode in ('dev','ai') else 150)
    require(check()==digest(trial),'Unerwarteter BOOT-Inhalt nach Test')
    print('Recovery erreichbar. Stelle Original wieder her.',flush=True)
    write_boot(original,digest(trial))
    print('Original-BOOT wiederhergestellt. Recovery bleibt geöffnet.')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode',choices=['check','check-m22','install-m22','check-m21','install-m21','check-m20','install-m20','check-m19','install-m19','check-lab-app','install-lab','install-lab-app','test','usb','dev','ai','wifi','scan','join','link','screen','touch','internet','https','restore'])
    try:
        main(parser.parse_args().mode)
    except (RuntimeError, OSError, subprocess.SubprocessError, KeyboardInterrupt) as exc:
        print('Abbruch:',exc)
        if not boot_write_started:
            raise SystemExit('BOOT wurde in diesem Lauf nicht beschrieben.')
        raise SystemExit('Falls BOOT geändert wurde: im Recovery ./host/boot-test.py restore ausführen.')
