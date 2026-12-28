"""Offline model only. No network entry point. Run on disposable test roots."""
import hashlib
import os
from pathlib import Path
import shutil
import unicodedata
from datetime import datetime, timezone

RESERVED = {'CON','PRN','AUX','NUL'} | {f'{prefix}{i}' for i in range(1,10) for prefix in ('COM','LPT')}


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as data:
        for block in iter(lambda: data.read(8192), b''):
            h.update(block)
    return h.hexdigest()


class Card:
    def __init__(self, root):
        self.root = Path(root).resolve(strict=True)
        self.authorized = True

    def path(self, name):
        if not self.authorized:
            raise PermissionError('Grant revoked')
        if len(name.encode('utf-8')) > 480:
            raise ValueError('Too long')
        path = self.root
        for part in name.split('/'):
            if (not part or part[0] in ' .' or part[-1] in '. ' or
                len(part.encode('utf-8')) > 120 or part.split('.')[0].upper() in RESERVED or
                unicodedata.normalize('NFC',part) != part or
                any(ch in '\\:*?"<>|' or unicodedata.category(ch)[0]=='C' for ch in part)):
                raise ValueError('Unsafe name')
            path /= part
            if path.is_symlink():
                raise ValueError('Symlink')
        return path

    def create(self, name):
        self.path(name).mkdir()

    def browse(self, folder, search=''):
        with os.scandir(self.path(folder)) as entries:
            for entry in entries:
                if entry.name.startswith('.') or entry.is_symlink():
                    continue
                if search.casefold() in entry.name.casefold():
                    yield entry.name, entry.stat().st_size

    def receive(self, name, length, checksum, offset=0, free=None):
        dest = self.path(name)
        if length < 0 or length > 0xffffffff or not 0 <= offset <= length:
            raise ValueError('Range')
        key = hashlib.sha256(f'{name}\0{length}\0{checksum}'.encode()).hexdigest()
        stage = dest.parent / ('.'+key+'.part')
        if stage.is_symlink():
            raise ValueError('Symlink')
        if (stage.stat().st_size if stage.exists() else 0) != offset:
            raise ValueError('Wrong offset')
        if (free if free is not None else shutil.disk_usage(dest.parent).free) < length-offset:
            raise OSError('Full')
        if not stage.exists():
            stage.touch(exist_ok=False)
        return Incoming(self, name, stage, length, checksum)


class Incoming:
    def __init__(self, card, name, stage, length, checksum):
        self.card, self.name, self.stage = card, name, stage
        self.length, self.checksum = length, checksum

    def append(self, offset, data):
        self.card.path(self.name)
        if not 0 < len(data) <= 32768 or offset+len(data)>self.length:
            raise ValueError('Range')
        with self.stage.open('ab') as out:
            if out.tell() != offset:
                raise ValueError('Wrong offset')
            if out.write(data) != len(data):
                raise OSError('Short write')

    def cancel(self):
        self.card.path(self.name)
        self.stage.unlink()

    def finish(self, conflict='skip'):
        target = self.card.path(self.name)
        if self.stage.stat().st_size != self.length or digest(self.stage) != self.checksum:
            raise ValueError('Checksum')
        if target.exists():
            if conflict == 'skip':
                self.cancel()
                return None
            if conflict == 'both':
                for i in range(1,10000):
                    candidate = target.with_name(f'{target.stem} ({i}){target.suffix}')
                    if not candidate.exists():
                        target = candidate
                        break
                else:
                    raise FileExistsError()
            elif conflict == 'backup':
                stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
                backup = target.with_name(f'{target.name}.{stamp}.bak')
                with target.open('rb') as src, backup.open('xb') as out:
                    shutil.copyfileobj(src,out,8192)
                    out.flush()
                    os.fsync(out.fileno())
                if digest(target)!=digest(backup):
                    raise OSError('Backup mismatch')
                self.stage.replace(target)
                return target
            else:
                raise ValueError('Conflict choice')
        # Single-writer simulation. Actual FAT promotion requires device tests.
        self.stage.rename(target)
        return target
