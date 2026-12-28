"""DL02 *host-only* mutual TLS laboratory, with no file commands or LAN listener.

Runs both roles over a local socketpair. Nothing here establishes DSi TLS
support. Never connect this module to the existing unauthenticated DL01 path.
"""
from dataclasses import dataclass
import concurrent.futures
import hashlib
import hmac
import secrets
import socket
import ssl
import struct
import subprocess
import tempfile
from pathlib import Path

ALPN = 'dsilink-lab-dl02'
MAGIC = b'DL02'
BLOCK = 8192
CHUNKS = 3
NONCE = 32
HEADER = struct.Struct('!4sBBHI32s')
HELLO, ACCEPT, PROBE, ECHO, DIGEST, FINISH = range(1, 7)


class ProtocolError(ValueError):
    """The protected session must be closed; there is no fallback."""


@dataclass(frozen=True)
class Identity:
    cert: Path
    key: Path
    label: str


@dataclass(frozen=True)
class Pin:
    """One explicitly approved self-signed peer leaf certificate."""
    pem: str
    fingerprint: str

    @classmethod
    def approve(cls, certificate, confirmed_fingerprint):
        pem = Path(certificate).read_text(encoding='ascii').strip()
        if pem.count('-----BEGIN CERTIFICATE-----') != 1 or pem.count('-----END CERTIFICATE-----') != 1:
            raise ProtocolError('Pair exactly one peer leaf certificate')
        digest = cert_sha256(pem)
        if not hmac.compare_digest(digest, confirmed_fingerprint.lower()):
            raise ProtocolError('Pairing fingerprint mismatch')
        return cls(pem, digest)

    def verified_der(self):
        der = ssl.PEM_cert_to_DER_cert(self.pem)
        if not hmac.compare_digest(hashlib.sha256(der).hexdigest(),
                                   self.fingerprint):
            raise ProtocolError('Pairing trust record was changed')
        return der


def cert_sha256(pem):
    return hashlib.sha256(ssl.PEM_cert_to_DER_cert(pem)).hexdigest()


def generate_test_identity(parent, label):
    """Create a disposable P-256 identity using the host OpenSSL CSPRNG.

    Pass a private TemporaryDirectory exclusively owned by this process;
    this is not a persistent credential store or DSi provisioning tool.
    """
    if label not in ('host', 'device', 'stranger'):
        raise ValueError('Unknown test identity label')
    folder = Path(parent) / label
    folder.mkdir(mode=0o700)
    cert = folder / 'identity.pem'
    key = folder / 'identity.key'
    subprocess.run([
        'openssl', 'req', '-x509', '-newkey', 'ec',
        '-pkeyopt', 'ec_paramgen_curve:prime256v1',
        '-noenc', '-days', '1', '-subj', f'/CN={label}',
        '-addext', f'subjectAltName=DNS:{label}',
        '-addext', 'basicConstraints=critical,CA:FALSE',
        '-addext', 'keyUsage=critical,digitalSignature',
        '-addext', 'extendedKeyUsage=serverAuth,clientAuth',
        '-out', str(cert), '-keyout', str(key),
    ], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    key.chmod(0o600)
    return Identity(cert, key, label)


def fingerprint(identity):
    return cert_sha256(identity.cert.read_text(encoding='ascii'))


def context(identity, approved, *, server):
    """A new context for one connection, bound to exactly one trusted peer."""
    if not isinstance(approved, Pin):
        raise ProtocolError('No approved peer; pairing required')
    approved.verified_der()
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER if server
                         else ssl.PROTOCOL_TLS_CLIENT)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_3
    ctx.maximum_version = ssl.TLSVersion.TLSv1_3
    ctx.verify_mode = ssl.CERT_REQUIRED
    ctx.load_cert_chain(identity.cert, identity.key)
    # No system CA bundle, and no insecure unverified mode.
    ctx.load_verify_locations(cadata=ssl.DER_cert_to_PEM_cert(approved.verified_der()))
    ctx.set_alpn_protocols([ALPN])
    ctx.options |= ssl.OP_NO_TICKET
    if server:
        ctx.num_tickets = 0
    return ctx


def bind_authenticated_peer(tls, approved):
    """Call before reading *or* writing any application data."""
    if tls.version() != 'TLSv1.3' or tls.selected_alpn_protocol() != ALPN:
        raise ProtocolError('Incompatible TLS application protocol')
    if tls.session_reused:
        raise ProtocolError('Session resumption disabled in laboratory')
    if not hmac.compare_digest(tls.getpeercert(binary_form=True) or b'',
                               approved.verified_der()):
        raise ProtocolError('Unexpected peer certificate')


def exact(sock, n):
    if not 0 <= n <= BLOCK:
        raise ProtocolError('Invalid read length')
    data = bytearray()
    while len(data) < n:
        part = sock.recv(n - len(data))
        if not part:
            raise EOFError('Protected session disconnected')
        data.extend(part)
    return bytes(data)


def send_frame(sock, op, seq, nonce, payload=b''):
    if (op not in range(HELLO, FINISH + 1) or not 1 <= seq <= 5
            or len(nonce) != NONCE or len(payload) > BLOCK):
        raise ProtocolError('Invalid outbound frame')
    sock.sendall(HEADER.pack(MAGIC, op, 0, seq, len(payload), nonce) + payload)


def recv_frame(sock, op, seq, length, nonce=None):
    actual_magic, actual_op, flags, actual_seq, actual_length, actual_nonce = (
        HEADER.unpack(exact(sock, HEADER.size)))
    # Reject unexpected or overflowing lengths before allocating or reading.
    if (actual_magic != MAGIC or actual_op != op or flags != 0
            or actual_seq != seq or actual_length != length
            or not 0 <= length <= BLOCK):
        raise ProtocolError('Unexpected frame version, opcode, sequence or length')
    if nonce is not None and not hmac.compare_digest(actual_nonce, nonce):
        raise ProtocolError('Wrong session challenge')
    return actual_nonce, exact(sock, length)


def pattern(index):
    start = index * BLOCK
    return bytes(i % 251 for i in range(start, start + BLOCK))


def host_probe(tls):
    """After pin validation, send and verify exact generated probe data."""
    nonce = secrets.token_bytes(NONCE)
    send_frame(tls, HELLO, 1, nonce)
    recv_frame(tls, ACCEPT, 1, 0, nonce)
    digest = hashlib.sha256()
    for index in range(CHUNKS):
        data = pattern(index)
        send_frame(tls, PROBE, index + 2, nonce, data)
        _, echo = recv_frame(tls, ECHO, index + 2, BLOCK, nonce)
        if echo != data:
            raise ProtocolError('Probe bytes differ')
        digest.update(echo)
    send_frame(tls, DIGEST, 5, nonce, digest.digest())
    recv_frame(tls, FINISH, 5, 0, nonce)
    return digest.hexdigest()


def device_probe(tls):
    """A host process emulating only the application protocol, not the DSi."""
    nonce, _ = recv_frame(tls, HELLO, 1, 0)
    send_frame(tls, ACCEPT, 1, nonce)
    digest = hashlib.sha256()
    for index in range(CHUNKS):
        _, data = recv_frame(tls, PROBE, index + 2, BLOCK, nonce)
        if data != pattern(index):
            raise ProtocolError('Probe bytes differ')
        digest.update(data)
        send_frame(tls, ECHO, index + 2, nonce, data)
    _, result = recv_frame(tls, DIGEST, 5, digest.digest_size, nonce)
    if not hmac.compare_digest(result, digest.digest()):
        raise ProtocolError('Probe digest differs')
    send_frame(tls, FINISH, 5, nonce)
    return digest.hexdigest()


def local_exchange(host, host_pin, device, device_pin, *, client_operation=device_probe):
    """Run the host reference over connected local sockets, not a listener."""
    server_ctx = context(host, host_pin, server=True)
    client_ctx = context(device, device_pin, server=False)
    left, right = socket.socketpair()
    left.settimeout(3)
    right.settimeout(3)

    def serve():
        with server_ctx.wrap_socket(left, server_side=True) as tls:
            bind_authenticated_peer(tls, host_pin)
            return host_probe(tls)

    with left, right, concurrent.futures.ThreadPoolExecutor(1) as pool:
        future = pool.submit(serve)
        with client_ctx.wrap_socket(right, server_hostname='host') as tls:
            bind_authenticated_peer(tls, device_pin)
            result = client_operation(tls)
        verified = future.result(timeout=4)
        if verified != result:
            raise ProtocolError('Both laboratory roles did not complete identically')
        return verified


def main():
    print('HOST-ONLY TLS LAB • no DSi, LAN listener, or user files')
    with tempfile.TemporaryDirectory(prefix='dsilink-m2-') as root:
        host = generate_test_identity(root, 'host')
        device = generate_test_identity(root, 'device')
        # Both are locally generated, trusted by this single test process.
        # This is deliberately not remote pairing or an authorization UI.
        host_fp = fingerprint(host)
        device_fp = fingerprint(device)
        print(f'Disposable host fingerprint:   {host_fp}')
        print(f'Disposable device fingerprint: {device_fp}')
        host_pin = Pin.approve(device.cert, device_fp)
        device_pin = Pin.approve(host.cert, host_fp)
        digest = local_exchange(host, host_pin, device, device_pin)
        print(f'TLS 1.3, mTLS + exact certificate pins + DL02 verified: {digest}')
    print('Disposable identities deleted. DSi user-file release remains gated.')


if __name__ == '__main__':
    main()
