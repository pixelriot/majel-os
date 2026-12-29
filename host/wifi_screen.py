"""Bounded display exchange on a TLS 1.3 PSK connection, no microphone or API."""
import secrets
import socket
import ssl

FRAME=(b'CLEAR\nTITLE HELLO GALAXY\nCOLOR CYAN\nTEXT RECEIVED OVER WIFI\n'
       b'TEXT TLS 1.3 / CONNECTED\nBAR CPU CPU\nBAR MEMORY RAM\nBAR BATTERY BAT\nSHOW\n')


def enable(packet):
    if not getattr(ssl,'HAS_PSK',False):
        raise RuntimeError('Python mit TLS-PSK-Unterstützung erforderlich.')
    packet[:6]=b'\nVIEW '+secrets.token_hex(16).encode()+b' '


VIEWS=(
    b'CLEAR\nTITLE HELLO GALAXY\nCOLOR CYAN\nTEXT TAP TO START\nTEXT ANYWHERE / 12 SECONDS\nBAR TAPS 0\nSHOW\n',
    b'CLEAR\nTITLE PROCESSOR\nCOLOR ORANGE\nTEXT TAP 1 / 3 RECEIVED\nBAR CPU CPU\nTEXT TAP FOR MEMORY\nSHOW\n',
    b'CLEAR\nTITLE MEMORY\nCOLOR PURPLE\nTEXT TAP 2 / 3 RECEIVED\nBAR MEMORY RAM\nTEXT TAP TO FINISH\nSHOW\n',
    b'CLEAR\nTITLE LINK COMPLETE\nCOLOR GREEN\nTEXT 3 / 3 TAPS RECEIVED\nBAR TAPS 100\nTEXT RETURNING TO RECOVERY\nSHOW\n',
)


def expect(channel,message):
    data=b''
    while len(data)<len(message):
        part=channel.recv(len(message)-len(data))
        if not part:raise EOFError
        data+=part
    if data!=message:
        raise ValueError('Unexpected TLS response')


def display(address,token,*,frame=FRAME,interactive=False,_loopback=False):
    peer=socket.inet_ntoa(address[:4]),int.from_bytes(address[4:],'big')
    if address[0]==0 or (address[0]==127 and not _loopback) or address[0]>=224 or peer[1]<1024:
        return False
    context=ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.minimum_version=context.maximum_version=ssl.TLSVersion.TLSv1_3
    # Mutual authentication with the single-use USB-provisioned PSK.
    context.check_hostname=False
    context.verify_mode=ssl.CERT_NONE
    context.set_psk_client_callback(lambda hint: ('tp-screen',token))
    stage="TCP-Verbindung"
    try:
        with socket.socket(socket.AF_INET,socket.SOCK_STREAM) as sock:
            sock.setsockopt(socket.SOL_SOCKET,socket.SO_DONTROUTE,1)
            sock.settimeout(5)
            sock.connect(peer)
            stage="TLS-Handshake"
            with context.wrap_socket(sock) as channel:
                if not channel.session_reused:
                    return False
                views=VIEWS if interactive else (frame,)
                for index,view in enumerate(views,1):
                    stage="Ansicht senden"
                    channel.sendall(view)
                    stage="ACK SHOW empfangen"
                    expect(channel,b'ACK SHOW\n')
                    stage="Empfang bestätigen"
                    if index==len(views):
                        channel.sendall(b'K')
                        return True
                    channel.sendall(b'T')
                    print(f'Ansicht {index} bestätigt. Jetzt einmal tippen.',flush=True)
                    stage="TAP empfangen"
                    channel.settimeout(14)
                    expect(channel,b'TAP\n')
                    channel.settimeout(5)
                    print(f'Galaxy über WLAN > TAP {index}/3',flush=True)
    except (OSError,EOFError,ValueError) as err:
        reason=getattr(err,'reason',None) or getattr(err,'errno',None)
        detail=f' ({reason})' if reason else ''
        print(f'TLS-Bildschirmtest – {stage} – {type(err).__name__}{detail}',flush=True)
        return False
