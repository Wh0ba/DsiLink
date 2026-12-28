"""Run after make test desktop with a local X display and ImageMagick."""
import subprocess, sys, tempfile, tkinter as tk
from pathlib import Path
sys.path.insert(0,'DSiLink.pyz')
from dsilink import serve
from window import launch

loop=tk.Tk.mainloop
captured=False
def interact(self):
    def click():
        next(w for w in self.winfo_children() if isinstance(w,tk.Button)).invoke()
    def transfer():
        with tempfile.TemporaryDirectory() as d:
            subprocess.run([Path.cwd()/'tests/native','4747'],cwd=d,check=True,timeout=5)
    def capture():
        global captured
        if any('Verified' in self.getvar(w['textvariable']) for w in self.winfo_children()
               if isinstance(w,tk.Label) and w['textvariable']):
            subprocess.run(['import','-window',str(self.winfo_id()),'docs/Desktop-M2.png'],check=True)
            captured=True
        self.destroy()
    self.after(100,click)
    self.after(400,transfer)
    self.after(1100,capture)
    self.after(5000,self.destroy)
    loop(self)

tk.Tk.mainloop=interact
launch('127.0.0.1',4747,serve)
assert captured
