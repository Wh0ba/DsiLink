"""End-to-end C HTTP receiver over private process loopback, no DSi hardware."""
import hashlib
import http.client
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / 'tests' / 'localsend_http_host'
PREFIX = '/api/localsend/v2/'
INFO = {'alias':'Fixture Sender','version':'2.2','deviceModel':'PC',
        'deviceType':'desktop','fingerprint':'fixture-device','port':53317,
        'protocol':'http','download':False}
DATA = bytes(i%251 for i in range(131081))
STAGE = '.dsilink-incoming.part'

@unittest.skipUnless(BIN.is_file(),'compile with make localsend-test')
class Receiver(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.start()

    def start(self, reject=False):
        if hasattr(self,'proc'): self.stop()
        env = dict(os.environ)
        if reject: env['REJECT']='1'
        p = subprocess.Popen([str(BIN),str(self.root)],stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE,text=True,env=env)
        self.proc = p
        self.port = int(p.stdout.readline())
        self.addCleanup(self.stop)

    def stop(self):
        if getattr(self,'proc',None) is not None:
            self.proc.terminate()
            self.proc.communicate(timeout=2)
            self.proc = None

    def request(self,path,body=None,method='POST',headers=None,source=None):
        with_conn=http.client.HTTPConnection('127.0.0.1',self.port,timeout=4,
                       source_address=(source,0) if source else None)
        try:
            with_conn.request(method,PREFIX+path,body=body,headers=headers or {})
            r=with_conn.getresponse()
            return r.status,r.read()
        finally:
            with_conn.close()

    def offer(self,name='safe.bin',data=DATA,sha=True,extra=None):
        f={'id':'file-1','fileName':name,'size':len(data),'fileType':'application/octet-stream'}
        if sha: f['sha256']=hashlib.sha256(data).hexdigest()
        if extra: f.update(extra)
        return {'info':INFO,'files':{'file-1':f}}

    def prepare(self,offer=None):
        return self.request('prepare-upload',json.dumps(offer or self.offer()),
                            headers={'Content-Type':'application/json'})

    def accept(self,offer=None):
        status,body=self.prepare(offer)
        self.assertEqual(status,200,body)
        response=json.loads(body)
        return response['sessionId'],response['files']['file-1']

    def upload(self,s,t,data=DATA,source=None):
        return self.request(f'upload?token={t}&fileId=file-1&sessionId={s}',data,
                            headers={'Content-Type':'application/octet-stream'},source=source)

    def cancel(self,s):
        return self.request(f'cancel?sessionId={s}',b'')

    def wait_no_stage(self):
        end=time.monotonic()+2
        while (self.root/STAGE).exists() and time.monotonic()<end: time.sleep(.02)
        self.assertFalse((self.root/STAGE).exists())

    def test_register_info(self):
        status,body=self.request('register',json.dumps(INFO))
        self.assertEqual(status,200)
        peer=json.loads(body)
        self.assertEqual(peer['protocol'],'http')
        self.assertEqual(peer['port'],53317)
        self.assertFalse(peer['download'])
        self.assertEqual(self.request('info',method='GET')[0],200)
        self.assertEqual(self.request('download?sessionId=x&fileId=y',method='GET')[0],405)

    def test_transfer_and_replay(self):
        s,t=self.accept()
        self.assertEqual(self.upload(s,t)[0],200)
        self.assertEqual((self.root/'safe.bin').read_bytes(),DATA)
        self.wait_no_stage()
        self.assertEqual(self.upload(s,t)[0],403)

    def test_no_sender_digest_and_empty_file(self):
        for name,data in [('empty.bin',b''),('one.bin',b'x')]:
            s,t=self.accept(self.offer(name,data,sha=False))
            self.assertEqual(self.upload(s,t,data)[0],200)
            self.assertEqual((self.root/name).read_bytes(),data)

    def test_wrong_digest(self):
        s,t=self.accept(self.offer(extra={'sha256':'00'*32}))
        self.assertEqual(self.upload(s,t)[0],422)
        self.wait_no_stage()
        self.assertEqual(list(self.root.iterdir()),[])

    def test_wrong_token_and_cancel(self):
        s,t=self.accept()
        self.assertEqual(self.upload(s,'wrong')[0],403)
        self.assertEqual(self.cancel(s)[0],200)
        self.wait_no_stage()
        self.assertEqual(self.upload(s,t)[0],403)

    def test_other_peer_cannot_use_approved_offer(self):
        s,t=self.accept()
        self.assertEqual(self.upload(s,t,b'',source='127.0.0.2')[0],403)
        self.assertEqual(self.cancel(s)[0],200)
        self.wait_no_stage()

    def test_existing_file_preserved(self):
        existing=self.root/'SAFE.BIN'
        existing.write_bytes(b'original')
        self.assertEqual(self.prepare()[0],409)
        self.assertEqual(existing.read_bytes(),b'original')

    def test_user_decline(self):
        self.start(reject=True)
        self.assertEqual(self.prepare()[0],403)
        self.assertEqual(list(self.root.iterdir()),[])

    def test_busy_one_file(self):
        s,t=self.accept()
        self.assertEqual(self.prepare()[0],409)
        self.assertEqual(self.cancel(s)[0],200)

    def test_wrong_size(self):
        s,t=self.accept()
        self.assertEqual(self.upload(s,t,DATA[:-1])[0],400)
        self.wait_no_stage()

    def test_disconnect_partial(self):
        s,t=self.accept()
        with socket.create_connection(('127.0.0.1',self.port),timeout=2) as c:
            c.sendall(f'POST {PREFIX}upload?sessionId={s}&fileId=file-1&token={t} HTTP/1.1\r\nHost: local\r\nContent-Length: {len(DATA)}\r\n\r\n'.encode()+DATA[:128])
        self.assertEqual(self.request('info',method='GET')[0],200)
        self.wait_no_stage()
        self.assertFalse((self.root/'safe.bin').exists())

    def test_headers_and_traversal(self):
        for header in (b'Content-Length: 0\r\nContent-Length: 0',b'Transfer-Encoding: gzip', b'Transfer-Encoding: chunked\r\nContent-Length: 0',
                       b'Content-Length: 42949672960',b'Content-Length: -1'):
            with socket.create_connection(('127.0.0.1',self.port),timeout=2) as c:
                c.sendall(b'POST '+PREFIX.encode()+b'prepare-upload HTTP/1.1\r\nHost: local\r\n'+header+b'\r\n\r\n')
                self.assertIn(b'400',c.recv(1024).split(b'\r\n',1)[0])
        for name in ['../other.bin','folder/a.bin','a%2fb.bin','CON.bin']:
            self.assertEqual(self.prepare(self.offer(name))[0],400,name)
        self.assertEqual(list(self.root.iterdir()),[])

    def test_100_continue(self):
        data=b'abc'
        s,t=self.accept(self.offer('tiny.bin',data))
        with socket.create_connection(('127.0.0.1',self.port),timeout=2) as c:
            c.sendall(f'POST {PREFIX}upload?sessionId={s}&fileId=file-1&token={t} HTTP/1.1\r\nHost: local\r\nContent-Length: 3\r\nExpect: 100-continue\r\n\r\n'.encode())
            self.assertIn(b'100 Continue',c.recv(100))
            c.sendall(data)
            self.assertIn(b'200 OK',c.recv(100))
        self.assertEqual((self.root/'tiny.bin').read_bytes(),data)

    def test_wrong_protocol_and_duplicate_batch(self):
        o=self.offer()
        o['info']=dict(INFO,protocol='https')
        self.assertEqual(self.prepare(o)[0],400)
        o=self.offer()
        o['files']['file-2']=dict(o['files']['file-1'],id='file-2',fileName='SAFE.bin')
        self.assertEqual(self.prepare(o)[0],400)


    def test_multi_batch_out_of_order(self):
        o=self.offer()
        o['files']['file-2']=dict(o['files']['file-1'],id='file-2',fileName='other.bin')
        status,body=self.prepare(o)
        self.assertEqual(status,200,body)
        r=json.loads(body); session=r['sessionId']
        self.assertEqual(set(r['files']),{'file-1','file-2'})
        self.assertNotEqual(r['files']['file-1'],r['files']['file-2'])
        path=f"upload?sessionId={session}&fileId=file-2&token={r['files']['file-2']}"
        self.assertEqual(self.request(path,DATA)[0],200)
        self.assertEqual(self.request(path,DATA)[0],403)
        self.assertEqual(self.upload(session,r['files']['file-1'])[0],200)
        self.assertEqual((self.root/'safe.bin').read_bytes(),DATA)
        self.assertEqual((self.root/'other.bin').read_bytes(),DATA)

    def test_multi_cancel_preserves_completed(self):
        o=self.offer()
        o['files']['file-2']=dict(o['files']['file-1'],id='file-2',fileName='other.bin')
        status,body=self.prepare(o)
        self.assertEqual(status,200,body)
        r=json.loads(body); session=r['sessionId']
        self.assertEqual(self.upload(session,r['files']['file-1'])[0],200)
        self.assertEqual(self.cancel(session)[0],200)
        self.assertEqual((self.root/'safe.bin').read_bytes(),DATA)
        self.assertFalse((self.root/'other.bin').exists())
        self.wait_no_stage()

    def chunk_upload(self,s,t,pieces):
        conn=http.client.HTTPConnection('127.0.0.1',self.port,timeout=4)
        try:
            conn.request('POST',PREFIX+f'upload?sessionId={s}&fileId=file-1&token={t}',
                         body=iter(pieces),headers={'Content-Type':'application/octet-stream'},
                         encode_chunked=True)
            r=conn.getresponse()
            return r.status,r.read()
        finally:
            conn.close()

    def test_streamed_chunked_upload(self):
        s,t=self.accept()
        status,body=self.chunk_upload(s,t,(DATA[i:i+1729] for i in range(0,len(DATA),1729)))
        self.assertEqual(status,200,body)
        self.assertEqual((self.root/'safe.bin').read_bytes(),DATA)
        self.wait_no_stage()

    def test_chunked_empty_upload(self):
        s,t=self.accept(self.offer('empty.bin',b''))
        self.assertEqual(self.chunk_upload(s,t,[])[0],200)
        self.assertEqual((self.root/'empty.bin').read_bytes(),b'')

    def test_chunked_metadata(self):
        data=json.dumps(self.offer()).encode()
        conn=http.client.HTTPConnection('127.0.0.1',self.port,timeout=4)
        try:
            conn.request('POST',PREFIX+'prepare-upload',body=iter([data[:53],data[53:]]),
                         headers={'Content-Type':'application/json'},encode_chunked=True)
            res=conn.getresponse()
            self.assertEqual(res.status,200)
            body=json.loads(res.read())
        finally:
            conn.close()
        self.assertEqual(self.upload(body['sessionId'],body['files']['file-1'])[0],200)

    def test_chunked_too_short_or_long(self):
        for bad in (DATA[:-1],DATA+b'x'):
            s,t=self.accept()
            status,body=self.chunk_upload(s,t,[bad])
            self.assertEqual(status,400,body)
            self.assertIn(b'offer',body)
            self.wait_no_stage()
            self.assertEqual(list(self.root.iterdir()),[])

    def raw_chunk(self,s,t,encoded):
        with socket.create_connection(('127.0.0.1',self.port),timeout=4) as c:
            c.sendall(f'POST {PREFIX}upload?sessionId={s}&fileId=file-1&token={t} HTTP/1.1\r\nHost: local\r\nTransfer-Encoding: chunked\r\n\r\n'.encode()+encoded)
            r=http.client.HTTPResponse(c)
            r.begin()
            return r.status,r.read()

    def test_chunked_bad_framing_and_trailer(self):
        for encoded in (b'Z\r\nabc\r\n0\r\n\r\n',b'3\r\nabcXX0\r\n\r\n',
                        b'3\r\nabc\r\n0\r\nContent-Length: 3\r\n\r\n',
                        b'FFFFFFFFFFFFFFFF\r\n',b'0\r\n\r\nJUNK'):
            s,t=self.accept(self.offer('tiny.bin',b'abc'))
            status,body=self.raw_chunk(s,t,encoded)
            self.assertEqual(status,400,body)
            self.wait_no_stage()
            self.assertEqual(list(self.root.iterdir()),[])

    def test_chunk_extensions_and_allowed_trailer(self):
        s,t=self.accept(self.offer('tiny.bin',b'abc'))
        self.assertEqual(self.raw_chunk(s,t,b'3;foo=bar\r\nabc\r\n0\r\nX-Test: okay\r\n\r\n')[0],200)
        self.assertEqual((self.root/'tiny.bin').read_bytes(),b'abc')

    def test_chunked_interrupted(self):
        s,t=self.accept()
        with socket.create_connection(('127.0.0.1',self.port),timeout=2) as c:
            c.sendall(f'POST {PREFIX}upload?sessionId={s}&fileId=file-1&token={t} HTTP/1.1\r\nHost: local\r\nTransfer-Encoding: chunked\r\n\r\n8000\r\n'.encode()+DATA[:100])
        self.wait_no_stage()
        self.assertEqual(list(self.root.iterdir()),[])


    def test_parallel_three_clients_serialized(self):
        from concurrent.futures import ThreadPoolExecutor
        o=self.offer()
        for j in range(2,4):
            o['files'][f'file-{j}']=dict(o['files']['file-1'],id=f'file-{j}',fileName=f'other{j}.bin')
        status,body=self.prepare(o)
        self.assertEqual(status,200,body)
        r=json.loads(body)
        def send_one(fid):
            return self.request(f"upload?sessionId={r['sessionId']}&fileId={fid}&token={r['files'][fid]}",DATA)[0]
        with ThreadPoolExecutor(max_workers=3) as pool:
            self.assertEqual(list(pool.map(send_one,r['files'])),[200,200,200])
        self.assertEqual(len(list(self.root.iterdir())),3)
        self.assertTrue(all(p.read_bytes()==DATA for p in self.root.iterdir()))

    def test_sixteen_files(self):
        o=self.offer(data=b'x')
        for j in range(2,17):
            o['files'][f'file-{j}']=dict(o['files']['file-1'],id=f'file-{j}',fileName=f'file{j}.bin')
        status,body=self.prepare(o)
        self.assertEqual(status,200,body)
        r=json.loads(body);self.assertEqual(len(r['files']),16)
        for fid,token in r['files'].items():
            self.assertEqual(self.request(f"upload?sessionId={r['sessionId']}&fileId={fid}&token={token}",b'x')[0],200)
        self.assertEqual(len(list(self.root.iterdir())),16)
