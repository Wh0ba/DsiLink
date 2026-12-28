"""Regression checks for the experimental host lifecycle, not DSi security."""
from pathlib import Path
from queue import Queue
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'desktop'))
from dsilink import exact, serve, TOTAL
from lab_session import BoundedSocket, Cancelled, SessionControl


class LabSession(unittest.TestCase):
    def start(self):
        control = SessionControl()
        events = Queue()
        errors = []
        reports = []

        def report(line):
            reports.append(line)
            events.put(line)

        def worker():
            try:
                serve('127.0.0.1', 0, report, control)
            except Exception as exc:
                errors.append(exc)

        thread = threading.Thread(target=worker, daemon=True)
        thread.start()
        self.addCleanup(thread.join, 2)
        self.addCleanup(control.cancel)
        while True:
            event = events.get(timeout=2)
            if event.startswith('Waiting on'):
                port = int(event.split(':')[1].split()[0])
                return control, thread, port, errors, reports

    def test_stop_waiting(self):
        control, thread, port, errors, reports = self.start()
        control.cancel()
        thread.join(2)
        self.assertFalse(thread.is_alive())
        self.assertIsInstance(errors[0], Cancelled)
        with socket.socket() as other:
            other.settimeout(1)
            self.assertNotEqual(other.connect_ex(('127.0.0.1', port)), 0)
        self.assertFalse(any(line.startswith('Verified') for line in reports))

    def test_stop_connected_stalled_peer(self):
        control, thread, port, errors, reports = self.start()
        with socket.create_connection(('127.0.0.1', port), timeout=2) as peer:
            self.assertEqual(exact(peer, 20)[:4], b'DL01')
            control.cancel()
            thread.join(2)
        self.assertFalse(thread.is_alive())
        self.assertIsInstance(errors[0], Cancelled)
        self.assertFalse(any(line.startswith('Verified') for line in reports))

    def test_absolute_deadline(self):
        rx, tx = socket.socketpair()
        with rx, tx:
            ctl = SessionControl()
            channel = BoundedSocket(rx, ctl, seconds=0.15, idle=1)
            # Even though each byte arrives within the idle limit, do not
            # permit a drip feed to prolong a frame indefinitely.
            done = threading.Event()
            def feed():
                while not done.wait(0.01):
                    try:
                        tx.sendall(b'X')
                    except OSError:
                        break
            sender = threading.Thread(target=feed, daemon=True)
            sender.start()
            try:
                with self.assertRaises(TimeoutError):
                    exact(channel, 300)
            finally:
                done.set()
                sender.join(2)

    @unittest.skipUnless((ROOT / 'tests/native').exists(), 'compile native probe using make test')
    def test_c_probe_and_full_progress(self):
        control, thread, port, errors, reports = self.start()
        with tempfile.TemporaryDirectory() as directory:
            subprocess.run([str(ROOT / 'tests/native'), str(port)], cwd=directory,
                           check=True, timeout=5)
            thread.join(2)
            self.assertFalse(thread.is_alive())
            self.assertEqual(errors, [])
            paths = list(Path(directory).glob('*.bin'))
            self.assertEqual(len(paths), 1)
            self.assertEqual(paths[0].read_bytes(), bytes(i % 251 for i in range(TOTAL)))
        for phase in ('Upload', 'Readback'):
            self.assertEqual(len([x for x in reports if x.startswith(phase)]), 3)
            self.assertIn(f'{phase} 24,576 / 24,576 bytes', reports)
        self.assertTrue(reports[-1].startswith('Verified'))


if __name__ == '__main__':
    unittest.main()
