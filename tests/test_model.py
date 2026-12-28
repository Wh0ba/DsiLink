import hashlib, tempfile, unittest
from pathlib import Path
from sd_model import Card, digest

class Model(unittest.TestCase):
    def setUp(self):
        d=tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.root=Path(d.name)
        self.card=Card(self.root)
        self.card.create('صور')
        self.card.create('صور/test')
        self.name='صور/test/日本語.sav'

    def upload(self,data,choice='skip'):
        op=self.card.receive(self.name,len(data),hashlib.sha256(data).hexdigest())
        for pos in range(0,len(data),8192):
            op.append(pos,data[pos:pos+8192])
        return op.finish(choice)

    def test_zero_unicode_and_search(self):
        self.assertEqual(self.upload(b'').stat().st_size,0)
        self.assertEqual(list(self.card.browse('صور/test','語.SAV')),[('日本語.sav',0)])

    def test_conflicts_restore(self):
        original=self.upload(b'old')
        self.assertIsNone(self.upload(b'bad'))
        both=self.upload(b'copy','both')
        self.assertEqual(both.read_bytes(),b'copy')
        self.assertEqual(original.read_bytes(),b'old')
        self.upload(b'new','backup')
        backup=next(original.parent.glob('*.bak'))
        self.assertEqual(backup.read_bytes(),b'old')
        self.assertEqual(original.read_bytes(),b'new')
        self.upload(backup.read_bytes(),'backup')
        self.assertEqual(original.read_bytes(),b'old')

    def test_resume_reopen(self):
        data=bytes(range(251))*18000
        h=hashlib.sha256(data).hexdigest()
        for cut in (1,8192,16391,len(data)-1):
            op=self.card.receive(self.name,len(data),h)
            for i in range(0,cut,32768):
                op.append(i,data[i:min(i+32768,cut)])
            with self.assertRaises(ValueError):
                Card(self.root).receive(self.name,len(data),h,cut-1)
            resumed=Card(self.root).receive(self.name,len(data),h,cut)
            for i in range(cut,len(data),8192):
                resumed.append(i,data[i:i+8192])
            path=resumed.finish()
            self.assertEqual(digest(path),h)
            self.assertEqual(path.read_bytes(),data)
            path.unlink()

    def test_names(self):
        (self.root/'link').symlink_to(self.root.parent)
        for name in ['..','../bad','/abs','sd:/','a//b','a\\b','x.','x ','link/a','a\x00','AUX.bin','a'*121]:
            with self.assertRaises(ValueError,msg=name):
                self.card.path(name)

    def test_revoke_cancel(self):
        op=self.card.receive(self.name,3,'00')
        self.card.authorized=False
        with self.assertRaises(PermissionError): op.append(0,b'abc')
        self.card.authorized=True
        op.cancel()
        self.assertFalse(op.stage.exists())

    def test_bad_hash_and_space(self):
        old=self.upload(b'old')
        with self.assertRaises(OSError): self.card.receive(self.name,4,'00',free=3)
        op=self.card.receive(self.name,4,'00')
        op.append(0,b'xxxx')
        with self.assertRaises(ValueError): op.finish('backup')
        self.assertEqual(old.read_bytes(),b'old')
