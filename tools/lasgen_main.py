"""lasgen's entry (tools/lasgen.spec): gen.py, with the C of a big module's functions written by several processes.

With the other game already compiled nearly every piece is reused, and what is left is gen.py's own time: 214 s of
Scarlet's 235 on one core, 163 of them in emit_function (2026-12-25). Each function's C depends only on that function,
its labels and its jump tables, so helper processes write it and gen.main() gets it back in the order it asks: the files
are the same, byte for byte (tools/test_lasgen_main.py; the game's modules compared by hand).

Here and not in gen.py: gen.py is part of the game code's id (Makefile GAMELIB_ID), and a change there makes every player
recompile the game for the same C. LARECOMP_GEN_JOBS=<n>: that many helpers, for every module (0: none, gen.py as it is)."""
import array
import collections
import io
import multiprocessing as mp
import os
import sys
import threading
from concurrent.futures import ProcessPoolExecutor

import gen

MIN_TEXT = 32 << 20  # bytes of game code (not for sdk and subsdk0: done long before main, not worth the helpers' start)
BATCH_BYTES = 40000    # game code a helper is given at a time


class Ready(Exception):
    pass


def helper_count():
    try:
        return max(0, int(os.environ['LARECOMP_GEN_JOBS']))
    except (KeyError, ValueError):
        pass
    return max(0, min(6, (os.cpu_count() or 1) // 2, memory_gb() // 5))


def memory_gb():  # of the whole machine: the compilers run beside the helpers; 8 where it can't be told
    try:
        if os.name == 'nt':
            import ctypes

            class Status(ctypes.Structure):
                _fields_ = [('size', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [(n, ctypes.c_ulonglong) for n in 'abcdefg']
            s = Status(size=ctypes.sizeof(Status))
            return s.a >> 30 if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s)) else 8
        return os.sysconf('SC_PAGE_SIZE') * os.sysconf('SC_PHYS_PAGES') >> 30
    except (AttributeError, OSError, ValueError):
        return 8


# ---- a helper process
_module = None


class HelperModule(gen.Module):
    def boundaries(self):  # (main() has read the module and picked its patches: all a helper needs of it)
        global _module
        self.words = array.array('I', self.words)  # (0.4 GB less in each helper than as Python's own numbers)
        _module = self
        raise Ready


def helper_start(argv):
    parent = mp.parent_process()
    # (the generator killed: its helpers end too, whoever killed it)
    threading.Thread(target=lambda: (parent.join(), os._exit(1)), daemon=True).start()
    sys.argv = argv
    gen.Module = HelperModule
    out, sys.stdout = sys.stdout, io.StringIO()  # (its lines about the patches: said once, by the generator)
    try:
        gen.main()
    except Ready:
        pass
    finally:
        sys.stdout = out


def helper_emit(functions, hle):
    done = []
    for entry, end, labels, tables in functions:
        _module._refs = set()
        lines = _module.emit_function(entry, end, labels, tables, hle)
        done.append(('\n'.join(lines), _module._refs))
        _module.cache.clear()  # (no instruction is wanted twice: memory)
    return done


# ---- the generator
class ParallelModule(gen.Module):
    def __init__(self, *a):
        super().__init__(*a)
        self._scans, self._pool, self._out = {}, None, None
        self._helpers = helper_count() if self.hi - self.lo >= MIN_TEXT or 'LARECOMP_GEN_JOBS' in os.environ else 0

    def scan(self, entry, end):
        if self._helpers > 1 and not self._pool:  # (they read the module and get ready while this one looks for functions)
            # spawn: the same on every system, and no copy of this process's memory
            self._pool = ProcessPoolExecutor(self._helpers, mp.get_context('spawn'), helper_start, (list(sys.argv),))
            for _ in range(self._helpers):
                self._pool.submit(helper_emit, [], {})
        r = super().scan(entry, end)
        # (functions are only ever split: an entry's last scan is the one of its final end, and no entry goes away)
        self._scans[entry] = (end, r[0], r[2])
        return r

    def _results(self, hle):  # (entry, C, refs), in order
        if not self._pool:
            return
        batches, batch, size = collections.deque(), [], 0
        for a in sorted(self._scans):
            end, labels, tables = self._scans[a]
            batch.append((a, end, labels, tables))
            size += end - a
            if size >= BATCH_BYTES:
                batches.append(batch)
                batch, size = [], 0
        if batch:
            batches.append(batch)
        self.cache.clear()  # (the helpers have their own)
        waiting = collections.deque()
        while batches or waiting:
            while batches and len(waiting) < 4 * self._helpers:  # (a few ahead: the C of a whole module is over 1 GB)
                b = batches.popleft()
                waiting.append((b, self._pool.submit(helper_emit, b, {a: hle[a] for a, *_ in b if a in hle})))
            b, f = waiting.popleft()
            for (a, *_), (text, refs) in zip(b, f.result()):
                yield a, text, refs
        self.close()

    def close(self):
        if self._pool:
            self._pool.shutdown(wait=False, cancel_futures=True)
            self._pool = None

    def emit_function(self, entry, end, labels, tables, hle):
        if self._out is None:
            self._out = self._results(hle)
        try:
            a, text, refs = next(self._out)
            if a != entry:
                raise RuntimeError(f'function {a:#x} came for {entry:#x}')
        except StopIteration:  # (no helpers)
            return super().emit_function(entry, end, labels, tables, hle)
        except Exception as e:  # one was killed (memory), or couldn't start: the rest here, as gen.py does it
            print(f'{self.name}: helpers stopped ({type(e).__name__}: {e}): going on without them', file=sys.stderr)
            self._out = iter(())
            self.close()
            return super().emit_function(entry, end, labels, tables, hle)
        self._refs = refs
        return [text]


def main():
    gen.Module = ParallelModule
    gen.main()


if __name__ == '__main__':
    mp.freeze_support()
    main()
