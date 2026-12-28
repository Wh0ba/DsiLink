"""One-session desktop front end. The networking engine is shared with the CLI."""
from queue import Empty, Queue
from threading import Thread
import tkinter as tk
from tkinter import ttk
import time
from lab_session import Cancelled, SessionControl


def launch(ip, port, serve):
    root = tk.Tk()
    root.title('DSi Link 0.2 M2 Lab')
    root.configure(bg='#161d3c')
    root.resizable(False,False)
    root.columnconfigure(0,weight=1)
    events = Queue()
    status = tk.StringVar(value='Ready for a local test')
    action = tk.StringVar(value='Start test session')
    busy = False
    control = None
    history = []


    def line(row, value, size=11, color='#e1e6ff', pad=5, mono=False):
        widget = tk.Label(root, bg='#161d3c', fg=color, anchor='w', justify='left',
                  font=('Courier' if mono else 'Helvetica',size,'bold' if size>=16 else 'normal'),
                  wraplength=450, **({'text':value} if isinstance(value,str) else {'textvariable':value}))
        widget.grid(row=row,column=0,padx=28,pady=pad,sticky='ew')
        return widget

    line(0,'DSi Link',23,'#70edd5',(24,4))
    line(1,'DIAGNOSTIC MODE  /  ISOLATED LAN ONLY',10,'#b6c1ff',mono=True)
    line(2,'No encryption or pairing. Transfers only a generated 24 KiB test file.\nPersonal files and LocalSend are locked.',11)
    line(3,f'{ip} : {port}',18,'#ffffff',(23,9),True)
    line(4,status,12)
    progress=ttk.Progressbar(root,length=440,maximum=49152)
    progress.grid(row=5,column=0,sticky='ew',padx=28,pady=(8,20))
    log=tk.StringVar(value='No sessions yet')
    line(7,log,10,'#c7d0f5',(8,24),True)

    def worker(session):
        try:
            serve(ip, port, events.put, session)
        except Cancelled as error:
            events.put(str(error))
        except (OSError, ValueError, EOFError) as error:
            events.put(f'Failed · {error}')
        finally:
            events.put(None)

    def start():
        nonlocal busy, control
        if busy:
            control.cancel()
            status.set('Stopping session…')
            button.config(state='disabled')
            return
        busy=True
        control=SessionControl()
        progress['value']=0
        status.set('Opening session')
        action.set('Stop session')
        Thread(target=worker,args=(control,),daemon=True).start()

    def pump():
        nonlocal busy
        try:
            while True:
                item=events.get_nowait()
                if item is None:
                    busy=False
                    button.config(state='normal')
                    action.set('Start another session')
                    history.insert(0,f'{time.strftime("%H:%M:%S")}   {status.get()[:41]}')
                    log.set('\n'.join(history[:3]))
                    del history[3:]
                elif item.startswith('Verified'):
                    status.set(item.split('  SHA')[0])
                    progress['value']=49152
                else:
                    status.set(item)
                    if item.startswith(('Upload ', 'Readback ')):
                        value=int(item.split()[1].replace(',',''))
                        progress['value']=value+(24576 if item.startswith('Readback ') else 0)
        except Empty:
            pass
        root.after(60,pump)

    button=tk.Button(root,textvariable=action,bg='#70edd5',fg='#122144',activebackground='#a1f8e3',
        font=('Helvetica',12,'bold'),borderwidth=0,pady=10,command=start)
    button.grid(row=6,column=0,padx=28,pady=10,sticky='ew')
    root.bind('<Return>',lambda _event:start())
    def close():
        if busy:
            control.cancel()
        root.destroy()

    root.bind('<Escape>',lambda _event:close())
    root.protocol('WM_DELETE_WINDOW',close)
    pump()
    root.mainloop()
