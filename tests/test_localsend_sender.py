"""Independent HTTP peer + source directory regressions for native DSi sender."""
import hashlib
import http.server
import json
import pathlib
import subprocess
import tempfile
import threading
import unittest
import urllib.parse

ROOT = pathlib.Path(__file__).resolve().parents[1]
SENDER = ROOT / "tests" / "localsend_sender_host"
RECEIVER = ROOT / "tests" / "localsend_http_host"
PREFIX = "/api/localsend/v2/"

class Peer(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self,*args): pass
    def respond(self,code,body=b"",chunked=False):
        self.send_response(code)
        if chunked:
            self.send_header("Transfer-Encoding","chunked")
        else:
            self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection","close")
        self.end_headers()
        if chunked:
            for i in range(0,len(body),17):
                p=body[i:i+17]
                self.wfile.write(f"{len(p):x}\r\n".encode()+p+b"\r\n")
            self.wfile.write(b"0\r\n\r\n")
        elif body: self.wfile.write(body)
        self.close_connection=True
    def do_POST(self):
        server=self.server
        url=urllib.parse.urlsplit(self.path)
        raw=self.rfile.read(int(self.headers.get("Content-Length",0)))
        if url.path==PREFIX+"register":
            info=json.loads(raw)
            server.assert_equal(info["protocol"],"http")
            meta={"alias":"Mock receiver","version":"2.2","fingerprint":"mock-device",
                  "deviceModel":"PC","deviceType":"desktop","download":False}
            if server.mode=="https":meta["protocol"]="https"
            self.respond(200,json.dumps(meta).encode(),chunked=True);return
        if url.path==PREFIX+"prepare-upload":
            server.offered=json.loads(raw)["files"]
            server.tokens={k:"token-"+k for k in server.offered}
            if server.mode=="partial":
                server.tokens=dict(list(server.tokens.items())[:1])
            if server.mode=="unknown":server.tokens={"unknown-id":"bad-token"}
            if server.mode=="pin":self.respond(401);return
            if server.mode=="already":self.respond(204);return
            self.respond(200,json.dumps({"sessionId":"fixture-session","files":server.tokens}).encode(),chunked=True);return
        if url.path==PREFIX+"upload":
            q=urllib.parse.parse_qs(url.query)
            server.assert_equal(q["sessionId"],["fixture-session"])
            fid=q["fileId"][0];server.assert_equal(q["token"],[server.tokens[fid]])
            metadata=server.offered[fid]
            server.assert_equal(len(raw),metadata["size"])
            server.assert_equal(hashlib.sha256(raw).hexdigest(),metadata["sha256"])
            if server.mode=="fail-second" and server.saved:
                self.respond(422);return
            server.saved[metadata["fileName"]]=raw
            self.respond(200);return
        if url.path==PREFIX+"cancel":
            server.cancelled=True;self.respond(200);return
        self.respond(404)
@unittest.skipUnless(SENDER.is_file(),"compile sender harness")
class Sender(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup)
        self.root=pathlib.Path(self.tmp.name)
        self.a=b"\xff\xd8"+b"a"*23456+b"\xff\xd9"
        self.b=b"\xff\xd8"+bytes(range(256))*399+b"\xff\xd9"
        for folder,data in [("100NIN01",self.a),("101NIN02",self.b)]:
            d=self.root/folder;d.mkdir();(d/"HNI_0001.JPG").write_bytes(data)
            (d/"meta.dat").write_bytes(b"not photo")
            (d/"invalid.JPG").write_bytes(b"not jpeg")
        (self.root/"100NIN01"/"nested").mkdir()
        (self.root/"100NIN01"/"nested"/"hidden.JPG").write_bytes(self.a)
        (self.root/"100NIN01"/"link.JPG").symlink_to(self.root/"101NIN02"/"HNI_0001.JPG")
        self.expected={"100NIN01_HNI_0001.JPG":self.a,"101NIN02_HNI_0001.JPG":self.b}
    def peer(self,mode="all"):
        s=http.server.ThreadingHTTPServer(("127.0.0.1",0),Peer)
        s.mode=mode;s.offered={};s.saved={};s.cancelled=False;s.assert_equal=self.assertEqual
        t=threading.Thread(target=s.serve_forever,daemon=True);t.start()
        self.addCleanup(t.join,2);self.addCleanup(s.server_close);self.addCleanup(s.shutdown)
        return s
    def run_sender(self,s,expect=0,camera=True,root=None):
        before={str(p.relative_to(self.root)):p.read_bytes() for p in self.root.rglob("*") if p.is_file() and not p.is_symlink()}
        p=subprocess.run([str(SENDER),str(root or self.root),str(int(camera)),str(s.server_port)],capture_output=True,text=True,timeout=10)
        self.assertEqual(p.returncode,expect,(p.stdout,p.stderr))
        after={str(p.relative_to(self.root)):p.read_bytes() for p in self.root.rglob("*") if p.is_file() and not p.is_symlink()}
        self.assertEqual(before,after)
        return p.stdout
    def test_camera_multi_photo(self):
        s=self.peer();out=self.run_sender(s)
        self.assertIn("sent=2",out)
        self.assertEqual(s.saved,self.expected)
        self.assertTrue(all(x["fileType"]=="image/jpeg" for x in s.offered.values()))
    def test_partial_acceptance(self):
        s=self.peer("partial");out=self.run_sender(s)
        self.assertIn("accepted=1 sent=1 skipped=1",out)
        self.assertEqual(len(s.saved),1)
    def test_reject_unoffered_file(self):
        s=self.peer("unknown");self.assertIn("Invalid approval",self.run_sender(s,6));self.assertFalse(s.saved)
    def test_failed_second_cancel_preserves_first(self):
        s=self.peer("fail-second");out=self.run_sender(s,6)
        self.assertIn("sent=1",out);self.assertIn("http=422",out);self.assertTrue(s.cancelled);self.assertEqual(len(s.saved),1)
    def test_pin_and_https_rejected(self):
        s=self.peer("pin");self.assertIn("http=401",self.run_sender(s,6));self.assertFalse(s.saved)
        s=self.peer("https");self.assertIn("register failed",self.run_sender(s,5));self.assertFalse(s.offered)
    def test_no_upload_needed(self):
        s=self.peer("already");out=self.run_sender(s)
        self.assertIn("sent=0 skipped=2",out);self.assertFalse(s.saved)
    def test_sd_files_empty_and_binary(self):
        d=self.root/"sd";d.mkdir()
        (d/"notes.txt").write_bytes(b"");(d/"blob.bin").write_bytes(self.b)
        (d/"dir").mkdir();(d/"dir"/"hidden.txt").write_bytes(b"no")
        (d/"bad~1.txt").write_bytes(b"no")
        s=self.peer();out=self.run_sender(s,camera=False,root=d)
        self.assertIn("sent=2",out);self.assertEqual(s.saved,{"notes.txt":b"","blob.bin":self.b})
    def test_native_to_native(self):
        with tempfile.TemporaryDirectory() as target:
            p=subprocess.Popen([str(RECEIVER),target],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
            try:
                port=int(p.stdout.readline())
                class Server:server_port=port
                out=self.run_sender(Server())
                self.assertIn("sent=2",out)
                self.assertEqual({x.name:x.read_bytes() for x in pathlib.Path(target).iterdir()},self.expected)
            finally:
                p.terminate();p.communicate(timeout=2)


    def test_seventeen_selected_rejected_before_network(self):
        d=self.root/"many";d.mkdir()
        for n in range(17):(d/f"file{n}.txt").write_text("small")
        s=self.peer()
        self.run_sender(s,expect=4,camera=False,root=d)
        self.assertFalse(s.offered);self.assertFalse(s.saved)
