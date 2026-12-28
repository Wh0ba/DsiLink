"""Python TLS host to native C synthetic storage, over private AF_UNIX sockets."""
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'desktop'))
import secure_lab as lab

@unittest.skipUnless((ROOT / 'tests/secure_native').is_file(), 'run make test to compile C harness')
class NativeProtected(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        cls.host = lab.generate_test_identity(cls.temp.name, 'host')
        cls.device = lab.generate_test_identity(cls.temp.name, 'device')
        cls.stranger = lab.generate_test_identity(cls.temp.name, 'stranger')
        cls.pin = lab.Pin.approve(cls.device.cert, lab.fingerprint(cls.device))

    def exchange(self, operation, *, host=None, device=None, expect_pass=False):
        host = host or self.host
        device = device or self.device
        with tempfile.TemporaryDirectory() as root:
            # Only generated test data, in this disposable directory.
            left, right = socket.socketpair()
            left.settimeout(3)
            with left, right:
                with subprocess.Popen([ROOT/'tests/secure_native', str(right.fileno()),
                        str(device.cert), str(device.key), str(self.host.cert), root],
                        pass_fds=(right.fileno(),), stderr=subprocess.PIPE) as proc:
                    right.close()
                    ctx = lab.context(host, self.pin, server=True)
                    try:
                        with ctx.wrap_socket(left, server_side=True) as tls:
                            lab.bind_authenticated_peer(tls, self.pin)
                            operation(tls)
                    except (OSError, EOFError, ValueError) as e:
                        if expect_pass:
                            raise
                    finally:
                        if proc.poll() is None:
                            try: proc.wait(timeout=5)
                            except subprocess.TimeoutExpired:
                                proc.kill()
                                proc.wait()
                        stderr = proc.stderr.read().decode()
                if expect_pass:
                    self.assertEqual(proc.returncode, 0, stderr)
                    self.assertEqual((Path(root)/'synthetic.bin').read_bytes(),
                                     b''.join(lab.pattern(i) for i in range(3)))
                else:
                    self.assertNotEqual(proc.returncode, 0, stderr)
                    self.assertEqual(list(Path(root).iterdir()), [])

    def test_bidirectional_native(self):
        self.exchange(lab.host_probe, expect_pass=True)

    def test_untrusted_host(self):
        self.exchange(lab.host_probe, host=self.stranger)

    def test_untrusted_device(self):
        self.exchange(lab.host_probe, device=self.stranger)

    def test_interrupted_after_first_chunk(self):
        def operation(tls):
            nonce = b'A'*32
            lab.send_frame(tls, lab.HELLO, 1, nonce)
            lab.recv_frame(tls, lab.ACCEPT, 1, 0, nonce)
            lab.send_frame(tls, lab.PROBE, 2, nonce, lab.pattern(0))
            lab.recv_frame(tls, lab.ECHO, 2, lab.BLOCK, nonce)
        self.exchange(operation)

    def test_wrong_session_challenge(self):
        def operation(tls):
            nonce = b'A'*32
            lab.send_frame(tls, lab.HELLO, 1, nonce)
            lab.recv_frame(tls, lab.ACCEPT, 1, 0, nonce)
            lab.send_frame(tls, lab.PROBE, 2, b'B'*32, lab.pattern(0))
        self.exchange(operation)

    def test_wrong_digest(self):
        def operation(tls):
            nonce = b'C'*32
            lab.send_frame(tls, lab.HELLO, 1, nonce)
            lab.recv_frame(tls, lab.ACCEPT, 1, 0, nonce)
            for i in range(3):
                lab.send_frame(tls, lab.PROBE, i+2, nonce, lab.pattern(i))
                lab.recv_frame(tls, lab.ECHO, i+2, lab.BLOCK, nonce)
            lab.send_frame(tls, lab.DIGEST, 5, nonce, b'\0'*32)
        self.exchange(operation)

    def test_oversized_header(self):
        def operation(tls):
            nonce = b'D'*32
            lab.send_frame(tls, lab.HELLO, 1, nonce)
            lab.recv_frame(tls, lab.ACCEPT, 1, 0, nonce)
            tls.sendall(lab.HEADER.pack(lab.MAGIC, lab.PROBE, 0, 2, 0xffffffff, nonce))
        self.exchange(operation)
