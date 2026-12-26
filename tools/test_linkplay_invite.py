"""Link Play's invites (runtime/services/linkplay.c, tools/test_linkplay_invite.c): which typed public addresses are taken, an
invite made from one (issue #180: a router without UPnP) and read back, linkplay.ini, a new room code waiting for a
restart, and Scarlet and Violet finding, joining and sending to each other (over 127.0.0.1). No outside network, SDL or game files needed."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / 'linkplay-invite-test'
    coop = sorted(str(p.relative_to(ROOT)) for p in (ROOT / 'third_party/pokopia-coop').glob('*.c'))
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-O1', '-Wall', '-Iruntime', 'tools/test_linkplay_invite.c', 'runtime/services/linkplay.c'] + coop +
                   ['-o', str(exe), '-lm', '-lpthread'], cwd=ROOT, check=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith('LARECOMP_')}
    subprocess.run([str(exe), directory], check=True, env=env)
