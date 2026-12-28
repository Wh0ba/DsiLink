"""Pairing experiment. Uses host OpenSSL only. No device credentials."""
import concurrent.futures
import socket
import ssl
import subprocess
import tempfile
import unittest
from pathlib import Path


class Pairing(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        for label in ('host','device','stranger'):
            subprocess.run(['openssl','req','-x509','-newkey','ec','-pkeyopt',
                'ec_paramgen_curve:prime256v1','-noenc','-days','1','-subj',f'/CN={label}',
                '-addext',f'subjectAltName=DNS:{label}','-addext','basicConstraints=critical,CA:FALSE',
                '-out',label+'.pem','-keyout',label+'.key'],cwd=self.root,check=True,
                stderr=subprocess.PIPE)

    def context(self, identity, approved):
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER if identity=='host' else ssl.PROTOCOL_TLS_CLIENT)
        ctx.minimum_version = ssl.TLSVersion.TLSv1_3
        ctx.load_cert_chain(self.root/(identity+'.pem'),self.root/(identity+'.key'))
        ctx.verify_mode = ssl.CERT_REQUIRED
        ctx.load_verify_locations(self.root/(approved+'.pem'))
        return ctx

    def exchange(self, client='device', approved='device'):
        server_ctx=self.context('host',approved)
        client_ctx=self.context(client,'host')
        a,b=socket.socketpair()
        a.settimeout(3)
        b.settimeout(3)
        def serve():
            with server_ctx.wrap_socket(a,server_side=True) as s:
                self.assertEqual(s.getpeercert(binary_form=True),
                    ssl.PEM_cert_to_DER_cert((self.root/'device.pem').read_text()))
                s.sendall(b'DL01')
        with a,b,concurrent.futures.ThreadPoolExecutor(1) as pool:
            f=pool.submit(serve)
            with client_ctx.wrap_socket(b,server_hostname='host') as s:
                self.assertEqual(s.getpeercert(binary_form=True),
                    ssl.PEM_cert_to_DER_cert((self.root/'host.pem').read_text()))
                f.result()
                self.assertEqual(s.recv(4),b'DL01')

    def test_approved(self): self.exchange()
    def test_wrong_identity(self):
        with self.assertRaises(ssl.SSLError): self.exchange('stranger')
    def test_revoked(self):
        with self.assertRaises(ssl.SSLError): self.exchange(approved='stranger')
