"""Explicit isolated-LAN DL02 synthetic diagnostic for experimental DSi ROM.

No real files, auto discovery, public bind, plaintext fallback or production
security claim. The SDK entropy path uses a weak 32-bit PRNG; the device credential is
disposable and only for this experiment.
"""
import argparse
import ipaddress
from pathlib import Path
import shutil
import socket
import ssl
import tempfile
import time

from lab_session import BoundedSocket, SessionControl
from secure_lab import (Identity, Pin, ProtocolError, bind_authenticated_peer,
                        context, fingerprint, generate_test_identity, host_probe)

PORT = 4748
RFC1918 = tuple(ipaddress.IPv4Network(n) for n in
                 ('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16'))


def private_ip(value):
    try:
        ip = ipaddress.IPv4Address(value)
    except ipaddress.AddressValueError as exc:
        raise ValueError('Use a literal RFC1918 IPv4 address') from exc
    if not any(ip in network for network in RFC1918):
        raise ValueError('Use a literal RFC1918 IPv4 address')
    return str(ip)


def port_number(value):
    port = int(value)
    if not 1 <= port <= 65535:
        raise ValueError('Invalid port')
    return port


def provision(state, export, ip, port, *, report=print):
    """Create new directories only, copying a device-only disposable profile."""
    ip, port = private_ip(ip), port_number(port)
    state, export = Path(state), Path(export)
    # Disallow nested state/export paths and require both directories absent.
    sp, ep = state.resolve(), export.resolve()
    if sp == ep or sp in ep.parents or ep in sp.parents:
        raise ValueError('State and device export must be separate directories')
    created = []
    try:
        for folder in (state, export):
            folder.mkdir(mode=0o700)
            created.append(folder)
        with tempfile.TemporaryDirectory(prefix='dsilink-tls-lan-') as tmp:
            host = generate_test_identity(tmp, 'host')
            device = generate_test_identity(tmp, 'device')
            for src, dst in ((host.cert, state/'host.pem'),
                             (host.key, state/'host.key'),
                             (device.cert, state/'device.pem'),
                             (host.cert, export/'host.pem'),
                             (device.cert, export/'device.pem'),
                             (device.key, export/'device.key')):
                shutil.copyfile(src, dst)
                dst.chmod(0o600)
            (state/'peer.sha256').write_text(fingerprint(device)+'\n', encoding='ascii')
            (state/'host.sha256').write_text(fingerprint(host)+'\n', encoding='ascii')
            endpoint = f'{ip}\n{port}\n'.encode('ascii')
            (state/'endpoint.txt').write_bytes(endpoint)
            (export/'endpoint.txt').write_bytes(endpoint)
            report('Experimental only: DSi SDK entropy path is NOT cryptographically secure.')
            report(f'Host certificate SHA-256: {fingerprint(host)}')
            report(f'Device certificate SHA-256: {fingerprint(device)}')
        report(f'Copy the device export folder to sd:/DSiLinkTLSLab/ (four files).')
        report('Do not copy the PC state folder or host private key to SD.')
        report('Certificates expire within 24 hours. Delete disposable credentials after test.')
    except BaseException:
        for folder in reversed(created):
            shutil.rmtree(folder)
        raise


def load_state(state):
    state = Path(state)
    raw = (state/'endpoint.txt').read_bytes()
    if len(raw) > 48 or not raw.endswith(b'\n') or raw.count(b'\n') != 2:
        raise ProtocolError('Invalid endpoint profile')
    ip, port = raw.decode('ascii').splitlines()
    ip, port = private_ip(ip), port_number(port)
    host = Identity(state/'host.pem', state/'host.key', 'host')
    if fingerprint(host) != (state/'host.sha256').read_text(encoding='ascii').strip():
        raise ProtocolError('Host certificate changed; provision again')
    approved = Pin.approve(state/'device.pem', (state/'peer.sha256').read_text(
        encoding='ascii').strip())
    return ip, port, host, approved


def listen(state, *, isolated_lan, report=print):
    if not isolated_lan:
        raise ValueError('Confirm --isolated-lan; no internet or other peers')
    marker_path = Path(state)/'used'
    if marker_path.exists():
        raise FileExistsError('Disposable profile consumed; provision new keys')
    ip, port, host, approved = load_state(state)
    ctx = context(host, approved, server=True)
    report('Experimental TLS lab: weak DSi entropy path; NO confidentiality claim.')
    report(f'Host certificate SHA-256: {fingerprint(host)}')
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
        listener.bind((ip, port))
        listener.listen(1)
        # One listener attempt per disposable identity, including failure.
        # The exclusively created marker prevents accidental key reuse.
        with marker_path.open('x', encoding='ascii') as marker:
            marker.write('Disposable profile consumed; provision new keys.\n')
        listener.settimeout(120)
        report(f'One-shot listener on {ip}:{port}; expires in 120 s.')
        conn, remote = listener.accept()
        with conn:
            listener.close()  # No second connection/queued peer while transferring.
            private_ip(remote[0])
            conn.settimeout(15)
            t = time.monotonic()
            with ctx.wrap_socket(conn, server_side=True) as tls:
                bind_authenticated_peer(tls, approved)
                report(f'Pinned peer connected; host handshake {time.monotonic()-t:.3f} s.')
                t = time.monotonic()
                digest = host_probe(BoundedSocket(tls, SessionControl(), seconds=90, idle=15))
                report(f'Verified DL02 synthetic 24 KiB each direction: SHA-256 {digest}')
                report(f'Host transfer time: {time.monotonic()-t:.3f} s.')
                return digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('provision', help='Generate disposable lab identities')
    p.add_argument('--bind', required=True)
    p.add_argument('--port', type=port_number, default=PORT)
    p.add_argument('--state', required=True)
    p.add_argument('--export', required=True)
    r = sub.add_parser('serve', help='One synthetic probe with approved peer')
    r.add_argument('--state', required=True)
    r.add_argument('--isolated-lan', action='store_true', required=True)
    args = parser.parse_args()
    try:
        if args.command == 'provision':
            provision(args.state, args.export, args.bind, args.port)
        else:
            listen(args.state, isolated_lan=args.isolated_lan)
    except (OSError, ValueError, EOFError, ssl.SSLError) as exc:
        parser.exit(1, f'LAB FAILED: {exc}\n')
    except KeyboardInterrupt:
        parser.exit(130, 'LAB CANCELLED. Provision new credentials for next attempt.\n')


if __name__ == '__main__':
    main()
