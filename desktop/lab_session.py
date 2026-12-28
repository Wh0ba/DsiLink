"""Lifecycle controls for a single *synthetic* DL01 diagnostic session."""
import socket
from threading import Event, Lock
from time import monotonic


class Cancelled(Exception):
    """The operator cancelled a diagnostic."""


class SessionControl:
    def __init__(self):
        self._cancel = Event()
        self._lock = Lock()
        self._client = None

    def check(self):
        if self._cancel.is_set():
            raise Cancelled('Stopped. Inspect the probe folder for any completed .bin or .tmp.')

    def cancel(self):
        self._cancel.set()
        # Shutdown interrupts recv/sendall on the worker, without closing a
        # descriptor it owns. The worker's context manager closes it.
        with self._lock:
            if self._client is not None:
                try:
                    self._client.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass

    def attach(self, client):
        with self._lock:
            self.check()
            self._client = client

    def detach(self):
        with self._lock:
            self._client = None


class BoundedSocket:
    """A socket adapter with both absolute and idle deadlines."""
    def __init__(self, sock, control, seconds=120, idle=20):
        self.sock = sock
        self.control = control
        self.deadline = monotonic() + seconds
        self.idle = idle

    def _prepare(self):
        self.control.check()
        remaining = self.deadline - monotonic()
        if remaining <= 0:
            raise TimeoutError('Diagnostic transfer deadline exceeded')
        self.sock.settimeout(min(self.idle, remaining))

    def recv(self, n):
        self._prepare()
        result = self.sock.recv(n)
        self.control.check()
        return result

    def sendall(self, data):
        self._prepare()
        self.sock.sendall(data)
        self.control.check()
