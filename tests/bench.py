"""Local synthetic microbenchmark. Never estimates handheld throughput."""
import hashlib, socket, tempfile, threading, time, tracemalloc

TOTAL=16*1024*1024
print('Host local socket pair + temp file + SHA-256, no radio or TLS')
print('chunk_KiB,total_bytes,seconds,MiB_per_second,peak_traced_Python_bytes')
for n in (8192,16384,32768):
    with tempfile.TemporaryFile() as out:
        sender,receiver=socket.socketpair()
        def emit():
            with sender:
                chunk=b'X'*n
                for i in range(TOTAL//n):
                    sender.sendall(chunk)
        with receiver:
            receiver.settimeout(10)
            tracemalloc.start()
            start=time.perf_counter()
            task=threading.Thread(target=emit)
            task.start()
            h=hashlib.sha256()
            while block:=receiver.recv(n):
                h.update(block)
                out.write(block)
            out.flush()
            task.join()
            elapsed=time.perf_counter()-start
            peak=tracemalloc.get_traced_memory()[1]
            tracemalloc.stop()
            assert out.tell()==TOTAL
            out.seek(0)
            assert hashlib.file_digest(out,'sha256').digest()==h.digest()
            print(f'{n//1024},{TOTAL},{elapsed:.6f},{16/elapsed:.2f},{peak}')
