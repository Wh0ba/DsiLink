"""No LAN sockets opened by these configuration and trust-boundary tests."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'desktop'))
import secure_lab as lab
import tls_lan_lab as lan


class LanLab(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.state = Path(tmp.name) / 'pc'
        self.export = Path(tmp.name) / 'DSiLinkTLSLab'
        lan.provision(self.state, self.export, '192.168.1.5', 4748,
                      report=lambda _: None)

    def test_device_only_export(self):
        self.assertEqual({p.name for p in self.export.iterdir()},
                         {'endpoint.txt', 'host.pem', 'device.pem', 'device.key'})
        self.assertEqual((self.export/'endpoint.txt').read_bytes(), b'192.168.1.5\n4748\n')
        self.assertFalse((self.export/'host.key').exists())
        self.assertFalse((self.state/'device.key').exists())
        ip, port, host, pin = lan.load_state(self.state)
        self.assertEqual((ip, port), ('192.168.1.5', 4748))
        self.assertEqual(pin.fingerprint,
                         lab.cert_sha256((self.export/'device.pem').read_text()))
        self.assertEqual(lab.fingerprint(host),
                         lab.cert_sha256((self.export/'host.pem').read_text()))

    def test_refuses_existing_dirs_and_nested_paths(self):
        with self.assertRaises(FileExistsError):
            lan.provision(self.state, self.export, '192.168.1.5', 4748)
        with self.assertRaisesRegex(ValueError, 'separate'):
            lan.provision(self.state, self.state/'nested', '192.168.1.5', 4748)

    def test_requires_private_literal(self):
        for bad in ('0.0.0.0', '127.0.0.1', '8.8.8.8', '169.254.1.2', 'localhost', '::1'):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                lan.private_ip(bad)
        self.assertEqual(lan.private_ip('172.16.0.7'), '172.16.0.7')

    def test_refuses_listener_without_explicit_isolation(self):
        with patch.object(lan.socket, 'socket') as sock:
            with self.assertRaisesRegex(ValueError, 'isolated-lan'):
                lan.listen(self.state, isolated_lan=False)
            sock.assert_not_called()

    def test_wrong_peer_certificate_rejected_before_listener(self):
        (self.state/'device.pem').write_bytes((self.state/'host.pem').read_bytes())
        with patch.object(lan.socket, 'socket') as sock:
            with self.assertRaisesRegex(lab.ProtocolError, 'fingerprint mismatch'):
                lan.listen(self.state, isolated_lan=True)
            sock.assert_not_called()

    def test_wrong_host_certificate_rejected_before_listener(self):
        (self.state/'host.pem').write_bytes((self.state/'device.pem').read_bytes())
        with patch.object(lan.socket, 'socket') as sock:
            with self.assertRaisesRegex(lab.ProtocolError, 'Host certificate changed'):
                lan.listen(self.state, isolated_lan=True)
            sock.assert_not_called()

    def test_one_shot_profile_refused_after_accept_timeout(self):
        with patch.object(lan.socket, 'socket') as constructor:
            listener = constructor.return_value.__enter__.return_value
            listener.accept.side_effect = TimeoutError
            with self.assertRaises(TimeoutError):
                lan.listen(self.state, isolated_lan=True, report=lambda _: None)
            listener.bind.assert_called_once_with(('192.168.1.5', 4748))
            self.assertTrue((self.state/'used').exists())
            with self.assertRaises(FileExistsError):
                lan.listen(self.state, isolated_lan=True, report=lambda _: None)
            self.assertEqual(listener.accept.call_count, 1)

    def test_reject_public_remote_before_tls(self):
        with patch.object(lan.socket, 'socket') as constructor:
            listener = constructor.return_value.__enter__.return_value
            conn = unittest.mock.MagicMock()
            listener.accept.return_value = conn, ('203.0.113.99', 32000)
            with self.assertRaises(ValueError):
                lan.listen(self.state, isolated_lan=True, report=lambda _: None)
            listener.close.assert_called_once()
            conn.settimeout.assert_not_called()


if __name__ == '__main__':
    unittest.main()
