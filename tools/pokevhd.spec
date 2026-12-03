# PyInstaller spec: the HD texture pack maker (tools/za/hd_pack.py) as a standalone onedir helper, so the start screen
# (Files > HD textures, runtime/ui/launcher.mm) can scale the game's textures from the player's own game files without
# Python. -> build/helper/pokevhd/ (pokevhd[.exe] + _internal/ with ooz and hd_native), built by tools/za/dist.sh and
# tools/za/dist-linux.sh, which put Real-ESRGAN (ncnn Vulkan, BSD-3-Clause) and (on Windows) texconv (DirectXTex, MIT)
# in pokevhd/tools/. Same command line as hd_pack.py.
import os
import sys

TOOLS = os.path.normpath(SPECPATH)
ROOT = os.path.dirname(TOOLS)
LIB = 'dll' if sys.platform == 'win32' else 'so'
OOZ = os.path.join(ROOT, 'build', 'ooz', 'ooz.dll' if sys.platform == 'win32' else 'libooz.so')
NATIVE = os.path.join(ROOT, 'build', 'hdnative', 'hd_native.' + LIB)

a = Analysis(
    [os.path.join(TOOLS, 'za', 'hd_pack.py')],
    pathex=[os.path.join(TOOLS, 'za')],
    binaries=[(OOZ, '.'), (NATIVE, '.')],  # (_internal/: hd_pack.py looks there, sys._MEIPASS)
    excludes=['tkinter', 'pydoc', 'doctest', 'unittest', 'pdb', 'IPython', 'setuptools', '_distutils_hack',
              'pkg_resources', 'ssl', '_ssl', '_hashlib'],
    noarchive=False,
)
pyz = PYZ(a.pure)
exe = EXE(
    pyz,
    a.scripts,
    exclude_binaries=True,
    name='pokevhd',
    console=True,  # (its lines go to textures/hd.log; no window on Windows: CREATE_NO_WINDOW)
    strip=sys.platform == 'darwin',
    upx=False,
)
coll = COLLECT(exe, a.binaries, a.datas, strip=sys.platform == 'darwin', upx=False, name='pokevhd')
