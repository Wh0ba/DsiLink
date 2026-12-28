"""Synthetic image fixtures; no phone photos or external decoder required."""
import hashlib
import os
from pathlib import Path
import random
import shutil
import struct
import subprocess
import tempfile
import unittest
import zlib

HERE = Path(__file__).resolve().parent
FIX = HERE / 'fixtures' / 'gallery'
BIN = HERE / 'localsend_image_host'

class GalleryTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.out = self.root / 'out.rgb'

    def call(self, *args):
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0')
        return subprocess.run([str(BIN), *map(str,args)], env=env,
                              capture_output=True,text=True,check=True,timeout=10).stdout

    def image(self,p,w=80,h=60,strict=True):
        before=hashlib.sha256(p.read_bytes()).digest()
        result=self.call(p,w,h,self.out,'strict' if strict else 'allow')
        self.assertEqual(before,hashlib.sha256(p.read_bytes()).digest())
        return int(result.split()[0].split('=')[1]),struct.unpack('<'+'H'*(w*h),self.out.read_bytes())

    def test_jpeg_camera_quadrants_and_preview(self):
        for name in ('640x480.jpg','641x481.jpg','4032x3024.jpg'):
            for w,h in ((80,60),(256,192)):
                with self.subTest(name=name,w=w):
                    status,pix=self.image(FIX/name,w,h)
                    self.assertEqual(status,0)
                    for x,y,expected in [(w//4,h//4,(31,0,0)),(w*3//4,h//4,(0,31,0)),(w//4,h*3//4,(0,0,31)),(w*3//4,h*3//4,(31,31,0))]:
                        p=pix[y*w+x]
                        self.assertTrue(p&0x8000)
                        actual=(p&31,(p>>5)&31,(p>>10)&31)
                        self.assertTrue(all(abs(a-b)<=3 for a,b in zip(actual,expected)),(name,actual,expected))

    def test_portrait_letterbox(self):
        for w,h in ((80,60),(256,192)):
            _,pix=self.image(FIX/'480x640.jpg',w,h)
            self.assertEqual(pix[h//2*w],0x8000)
            self.assertEqual(pix[h//2*w+w-1],0x8000)
            self.assertNotEqual(pix[(h//4)*w+w//2-4],0x8000)

    def test_png_alpha(self):
        status,pix=self.image(FIX/'alpha.png',256,192)
        self.assertEqual(status,0)
        self.assertEqual(set(pix),{0x8010})

    def test_unsupported_and_malformed(self):
        status,_=self.image(FIX/'progressive.jpg',strict=False)
        self.assertNotEqual(status,0)
        p=self.root/'broken.jpg'
        p.write_bytes(b'\xff\xd8'+b'\0'*30)
        self.assertNotEqual(self.image(p,strict=False)[0],0)
        p=self.root/'oversized.png'
        def chunk(tag, data):
            return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
        p.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',5000,5000,8,6,0,0,0))+chunk(b'IEND',b''))
        self.assertEqual(self.image(p,strict=False)[0],3)

    def test_inbox_grid_filter_selection_and_no_writes(self):
        inbox=self.root/'inbox';inbox.mkdir()
        shutil.copyfile(FIX/'640x480.jpg',inbox/'a.jpg')
        shutil.copyfile(FIX/'alpha.png',inbox/'b.PNG')
        (inbox/'file.txt').write_text('not an image')
        (inbox/'.hidden.jpg').write_bytes(b'invisible')
        (inbox/'nested').mkdir()
        snapshot={str(p.relative_to(inbox)):p.read_bytes() for p in inbox.rglob('*') if p.is_file()}
        self.assertIn('count=2',self.call('grid',inbox,self.out))
        pix=struct.unpack('<'+'H'*(256*192),self.out.read_bytes())
        self.assertEqual(pix[1*256+1],0x8000|31|(25<<5)|(5<<10))
        self.assertEqual(pix[1*256+86],0x8000|5|(28<<5)|(13<<10))
        self.assertEqual(snapshot,{str(p.relative_to(inbox)):p.read_bytes() for p in inbox.rglob('*') if p.is_file()})

    def test_modern_gallery_focused_preview_and_touch_controls(self):
        inbox=self.root/'inbox';inbox.mkdir()
        shutil.copyfile(FIX/'640x480.jpg',inbox/'a.jpg')
        shutil.copyfile(FIX/'alpha.png',inbox/'b.PNG')
        snapshot={p.name:p.read_bytes() for p in inbox.iterdir()}
        top=self.root/'top.rgb'
        self.assertIn('count=2 touch=OK',self.call('modern-grid',inbox,self.out,top))
        bottom=struct.unpack('<'+'H'*(256*192),self.out.read_bytes())
        preview=struct.unpack('<'+'H'*(256*192),top.read_bytes())
        def rgb555(r,g,b):return 0x8000|(r>>3)|((g>>3)<<5)|((b>>3)<<10)
        accent=rgb555(16,120,112)
        self.assertEqual(bottom[28*256+3],accent)   # focused image's frame
        self.assertEqual(bottom[28*256+87],accent)  # marked image's frame
        self.assertEqual(bottom[0],0xffff)  # controls/header on bottom
        p=bottom[44*256+24]  # color from focused image thumbnail
        self.assertGreaterEqual(p&31,28)
        self.assertLessEqual((p>>5)&31,3)
        p=preview[48*256+64]  # focused image in the top-screen stage
        self.assertGreaterEqual(p&31,28)
        self.assertLessEqual((p>>5)&31,3)
        self.assertEqual(snapshot,{p.name:p.read_bytes() for p in inbox.iterdir()})

    def test_mutated_and_truncated_inputs_under_sanitizers(self):
        rng=random.Random(41)
        for name in ('640x480.jpg','alpha.png'):
            original=(FIX/name).read_bytes()
            p=self.root/name
            for n in range(45):
                data=bytearray(original)
                if n%3==0:
                    data=data[:rng.randrange(8,len(data))]
                else:
                    for _ in range(1+n%8):
                        data[rng.randrange(2,len(data))]=rng.randrange(256)
                p.write_bytes(data)
                self.image(p,strict=False)
