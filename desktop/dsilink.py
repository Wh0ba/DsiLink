"""DSi Link lab host. Only the built-in probe is accepted."""
import argparse
import hashlib
import ipaddress
import secrets
import socket
import struct
from time import monotonic
from lab_session import BoundedSocket, Cancelled, SessionControl

HEADER = struct.Struct('!4sBBHIII')
BLOCK = 8192
TOTAL = BLOCK * 3
ERRORS = ['OK', 'Connection lost', 'Protocol error', 'Already exists',
          'Storage failure', 'Bad checksum or pattern', 'Insufficient space', 'Cancelled']


def exact(sock, n):
    data = bytearray()
    while len(data) < n:
        piece = sock.recv(n - len(data))
        if not piece:
            raise EOFError('Disconnected')
        data.extend(piece)
    return bytes(data)


def exchange(sock, op, seq, tid, offset, data=b''):
    sock.sendall(HEADER.pack(b'DL01', op, 0, seq, tid, offset, len(data)) + data)
    magic, code, flags, req, transfer, pos, size = HEADER.unpack(exact(sock, 20))
    if (magic, flags, req, transfer) != (b'DL01', 0, seq, tid):
        raise ValueError('Incorrect response ID')
    if code != 128:
        raise ValueError(ERRORS[code-128] if 129 <= code <= 135 else 'Unknown status')
    if size != {3:32, 4:BLOCK}.get(op,0) or pos != offset + (BLOCK if op in (2,4) else 0):
        raise ValueError('Incorrect offset or length')
    return exact(sock, size)


def run(sock, report=print, tid=None):
    tid = tid or secrets.randbelow(2**32-1) + 1
    sha = hashlib.sha256()
    exchange(sock, 1, 1, tid, 0)
    for i in range(3):
        start = i * BLOCK
        chunk = bytes(j % 251 for j in range(start, start+BLOCK))
        sha.update(chunk)
        exchange(sock, 2, i+2, tid, start, chunk)
        report(f'Upload {start+BLOCK:,} / {TOTAL:,} bytes')
    if exchange(sock, 3, 5, tid, TOTAL, sha.digest()) != sha.digest():
        raise ValueError('Readback mismatch')
    for i in range(3):
        start = i * BLOCK
        result = exchange(sock, 4, 6+i, tid, start)
        if result != bytes(j % 251 for j in range(start, start+BLOCK)):
            raise ValueError('Download mismatch')
        report(f'Readback {start+BLOCK:,} / {TOTAL:,} bytes')
    report(f'Verified sd:/DSiLink/{tid:08x}.bin  SHA-256 {sha.hexdigest()}')


def main():
    parser = argparse.ArgumentParser(description='Experimental diagnostic • real-file access and LocalSend locked')
    parser.add_argument('--gui', action='store_true')
    parser.add_argument('--version', action='version', version='DSi Link 0.2.0 M2 lab • DL01 diagnostic')
    parser.add_argument('--secure-lab', action='store_true',
                        help='run separate local DL02 TLS synthetic self-test (requires OpenSSL CLI)')
    parser.add_argument('--bind', default='127.0.0.1')
    parser.add_argument('--port', type=int, default=4747)
    parser.add_argument('--isolated-lan', action='store_true')
    args = parser.parse_args()
    if args.secure_lab:
        if args.gui or args.bind != '127.0.0.1' or args.port != 4747 or args.isolated_lan:
            parser.error('--secure-lab is local only; do not combine it with DL01 options')
        from secure_lab import main as secure_main
        try:
            return secure_main()
        except Exception as error:
            raise ValueError(f'Local TLS experiment failed: {error}') from None
    ip = ipaddress.IPv4Address(args.bind)
    if not ip.is_loopback and not (args.isolated_lan and any(ip in ipaddress.ip_network(n)
            for n in ('192.168.0.0/16', '10.0.0.0/8', '172.16.0.0/12'))):
        parser.error('Specify a private interface and --isolated-lan')
    if not 1 <= args.port <= 65535:
        parser.error('Invalid port')
    if args.gui:
        from window import launch
        return launch(ip, args.port, serve)
    serve(ip, args.port)


def serve(ip, port, report=lambda line: print(line, flush=True), control=None):
    """One probe, bounded listener and transfer; no real-file protocol."""
    control = control if control is not None else SessionControl()
    control.check()
    report('Experimental | no encryption or authentication | synthetic probe only')
    with socket.socket() as server:
        server.bind((str(ip), port))
        server.listen(1)
        # Polling avoids relying on close() interrupting accept() on Windows.
        deadline = monotonic() + 120
        report(f'Waiting on {ip}:{server.getsockname()[1]} for 120 seconds')
        while True:
            control.check()
            remaining = deadline - monotonic()
            if remaining <= 0:
                raise TimeoutError('No DSi connected within 120 seconds')
            server.settimeout(min(0.25, remaining))
            try:
                client, _peer = server.accept()
                break
            except socket.timeout:
                continue
        with client:
            # No new connection should be queued while this client runs.
            server.close()
            control.attach(client)
            try:
                report('Client connected · diagnostic bytes only')
                run(BoundedSocket(client, control), report)
            except (OSError, EOFError):
                control.check()
                raise
            finally:
                control.detach()


def entry():
    try:
        main()
    except (OSError, ValueError, EOFError, Cancelled) as error:
        raise SystemExit(str(error))


if __name__ == '__main__':
    entry()
