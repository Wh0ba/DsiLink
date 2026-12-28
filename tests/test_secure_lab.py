"""M2 host-only security regressions; no hardware, real files or LAN access."""
import concurrent.futures
import hashlib
from pathlib import Path
import socket
import ssl
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'desktop'))
import secure_lab as lab


class SecureLab(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory(prefix='dsilink-m2-tests-')
        cls.addClassCleanup(cls.temp.cleanup)
        cls.host = lab.generate_test_identity(cls.temp.name, 'host')
        cls.device = lab.generate_test_identity(cls.temp.name, 'device')
        cls.stranger = lab.generate_test_identity(cls.temp.name, 'stranger')
        cls.hp = lab.Pin.approve(cls.device.cert, lab.fingerprint(cls.device))
        cls.dp = lab.Pin.approve(cls.host.cert, lab.fingerprint(cls.host))

    def exchange(self, operation=lab.device_probe):
        return lab.local_exchange(self.host, self.hp, self.device, self.dp,
                                  client_operation=operation)

    def test_authenticated_synthetic_roundtrip(self):
        expected = hashlib.sha256(bytes(i % 251 for i in range(3 * lab.BLOCK))).hexdigest()
        self.assertEqual(self.exchange(), expected)

    def test_pin_confirmation_wrong(self):
        with self.assertRaisesRegex(lab.ProtocolError, 'fingerprint mismatch'):
            lab.Pin.approve(self.device.cert, lab.fingerprint(self.stranger))

    def test_tampered_pin_record(self):
        wrong = lab.Pin(self.hp.pem, '00' * 32)
        with self.assertRaisesRegex(lab.ProtocolError, 'trust record was changed'):
            lab.context(self.host, wrong, server=True)

    def test_revoked_peer(self):
        with self.assertRaisesRegex(lab.ProtocolError, 'No approved peer'):
            lab.local_exchange(self.host, None, self.device, self.dp)

    def test_unapproved_client_certificate(self):
        with self.assertRaises(ssl.SSLError):
            lab.local_exchange(self.host, self.hp, self.stranger, self.dp)

    def test_unapproved_host_certificate(self):
        with self.assertRaises(ssl.SSLError):
            lab.local_exchange(self.stranger, self.hp, self.device, self.dp)

    def test_missing_application_protocol(self):
        sctx = lab.context(self.host, self.hp, server=True)
        cctx = lab.context(self.device, self.dp, server=False)
        cctx.set_alpn_protocols(['other-protocol'])
        left, right = socket.socketpair()
        left.settimeout(2)
        right.settimeout(2)

        def server():
            with sctx.wrap_socket(left, server_side=True) as tls:
                lab.bind_authenticated_peer(tls, self.hp)

        with left, right, concurrent.futures.ThreadPoolExecutor(1) as pool:
            f = pool.submit(server)
            with cctx.wrap_socket(right, server_hostname='host') as tls:
                with self.assertRaisesRegex(lab.ProtocolError, 'Incompatible'):
                    lab.bind_authenticated_peer(tls, self.dp)
                with self.assertRaisesRegex(lab.ProtocolError, 'Incompatible'):
                    f.result(3)

    def test_plaintext_never_negotiated(self):
        ctx = lab.context(self.host, self.hp, server=True)
        left, right = socket.socketpair()
        left.settimeout(2)
        right.settimeout(2)

        def server():
            with ctx.wrap_socket(left, server_side=True) as tls:
                lab.bind_authenticated_peer(tls, self.hp)
                self.fail('Plaintext reached authenticated session')

        with left, right, concurrent.futures.ThreadPoolExecutor(1) as pool:
            f = pool.submit(server)
            right.sendall(b'DL01' + bytes(32))
            right.shutdown(socket.SHUT_WR)
            with self.assertRaises(ssl.SSLError):
                f.result(3)

    def test_old_session_replay_rejected(self):
        remembered = []
        def first(tls):
            nonce, _ = lab.recv_frame(tls, lab.HELLO, 1, 0)
            remembered.append(nonce)
            lab.send_frame(tls, lab.ACCEPT, 1, nonce)
            return 'intentionally disconnected'
        # Fresh session challenge, but deliberate disconnect during first probe.
        with self.assertRaises((EOFError, OSError)):
            self.exchange(first)

        def replay(tls):
            nonce, _ = lab.recv_frame(tls, lab.HELLO, 1, 0)
            self.assertNotEqual(nonce, remembered[0])
            lab.send_frame(tls, lab.ACCEPT, 1, remembered[0])
            return 'old-session frame replayed'
        with self.assertRaisesRegex(lab.ProtocolError, 'Wrong session challenge'):
            self.exchange(replay)

    def test_duplicate_sequence_rejected(self):
        def duplicate(tls):
            nonce, _ = lab.recv_frame(tls, lab.HELLO, 1, 0)
            lab.send_frame(tls, lab.ACCEPT, 1, nonce)
            lab.recv_frame(tls, lab.PROBE, 2, lab.BLOCK, nonce)
            lab.send_frame(tls, lab.ACCEPT, 1, nonce)
            return 'duplicate request'
        with self.assertRaisesRegex(lab.ProtocolError, 'Unexpected frame'):
            self.exchange(duplicate)

    def test_corrupt_probe_rejected(self):
        def corrupt(tls):
            nonce, _ = lab.recv_frame(tls, lab.HELLO, 1, 0)
            lab.send_frame(tls, lab.ACCEPT, 1, nonce)
            lab.recv_frame(tls, lab.PROBE, 2, lab.BLOCK, nonce)
            lab.send_frame(tls, lab.ECHO, 2, nonce, bytes(lab.BLOCK))
            return 'corrupt payload'
        with self.assertRaisesRegex(lab.ProtocolError, 'Probe bytes differ'):
            self.exchange(corrupt)

    def test_oversize_rejected_before_read(self):
        # Header declares four GiB; no body follows and parser must not block.
        left, right = socket.socketpair()
        with left, right:
            left.settimeout(1)
            right.sendall(lab.HEADER.pack(lab.MAGIC, lab.PROBE, 0, 2,
                                         0xffffffff, bytes(lab.NONCE)))
            with self.assertRaisesRegex(lab.ProtocolError, 'Unexpected frame'):
                lab.recv_frame(left, lab.PROBE, 2, lab.BLOCK, bytes(lab.NONCE))

    def test_truncated_frame_rejected(self):
        left, right = socket.socketpair()
        with left, right:
            right.sendall(lab.HEADER.pack(lab.MAGIC, lab.PROBE, 0, 2,
                                         lab.BLOCK, bytes(lab.NONCE)) + b'x')
            right.shutdown(socket.SHUT_WR)
            with self.assertRaises(EOFError):
                lab.recv_frame(left, lab.PROBE, 2, lab.BLOCK, bytes(lab.NONCE))


if __name__ == '__main__':
    unittest.main()
