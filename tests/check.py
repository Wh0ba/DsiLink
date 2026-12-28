from pathlib import Path
import os, socket, subprocess, sys, tempfile, unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'desktop'))
from dsilink import HEADER, exact, run, exchange, BLOCK, TOTAL

class Wire(unittest.TestCase):
    def setUp(self):
        d=tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.root=Path(d.name)
        self.path=self.root/'00000001.bin'

    def start(self,**env):
        with socket.socket() as server:
            server.bind(('127.0.0.1',0))
            server.listen()
            server.settimeout(4)
            self.proc=subprocess.Popen([ROOT/'tests/native',str(server.getsockname()[1])],
                cwd=self.root,env={**os.environ,**env})
            self.addCleanup(self.proc.wait,4)
            self.s=server.accept()[0]
            self.s.settimeout(3)
            self.addCleanup(self.s.close)

    def test_roundtrip(self):
        self.start()
        run(self.s,tid=1)
        self.assertEqual(self.proc.wait(3),0)
        self.assertEqual(self.path.read_bytes(),bytes(i%251 for i in range(TOTAL)))

    def test_duplicate(self):
        self.path.write_bytes(b'original')
        self.start()
        with self.assertRaisesRegex(ValueError,'Already exists'): run(self.s,tid=1)
        self.assertEqual(self.path.read_bytes(),b'original')

    def test_low_space(self):
        self.start(FULL='1')
        with self.assertRaisesRegex(ValueError,'Insufficient'): run(self.s,tid=1)
        self.assertFalse(list(self.root.iterdir()))

    def test_cancel(self):
        self.start(CANCEL='1')
        with self.assertRaisesRegex(ValueError,'Cancelled'): run(self.s,tid=1)
        self.assertEqual(self.proc.wait(3),7)
        self.assertFalse(list(self.root.iterdir()))

    def test_interruption(self):
        for n in (0,1,4096,8191):
            self.start()
            exchange(self.s,1,1,1,0)
            self.s.sendall(HEADER.pack(b'DL01',2,0,2,1,0,BLOCK)+bytes(n))
            self.s.close()
            self.assertEqual(self.proc.wait(3),1)
            self.assertFalse(list(self.root.iterdir()))
        self.test_roundtrip()

    def test_malformed(self):
        for seq,off,size in ((1,0,0xffffffff),(2,0,0),(1,1,0)):
            self.start()
            self.s.sendall(HEADER.pack(b'DL01',1,0,seq,1,off,size))
            self.assertEqual(exact(self.s,20)[4],130)
            self.assertEqual(self.proc.wait(3),2)

    def test_bad_pattern(self):
        self.start()
        exchange(self.s,1,1,1,0)
        with self.assertRaisesRegex(ValueError,'checksum'): exchange(self.s,2,2,1,0,bytes(BLOCK))
        self.assertEqual(self.proc.wait(3),5)
        self.assertFalse(list(self.root.iterdir()))

    def test_bad_digest(self):
        self.start()
        exchange(self.s,1,1,1,0)
        for i in range(3):
            exchange(self.s,2,i+2,1,i*BLOCK,bytes(j%251 for j in range(i*BLOCK,(i+1)*BLOCK)))
        with self.assertRaisesRegex(ValueError,'checksum'): exchange(self.s,3,5,1,TOTAL,bytes(32))
        self.assertEqual(self.proc.wait(3),5)
        self.assertFalse(list(self.root.iterdir()))

if __name__=='__main__': unittest.main(verbosity=2)
