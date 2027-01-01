from pathlib import Path
import subprocess as sp
import os,tempfile
exe=Path("build/VirtualExt4ExplorerCLI.exe").resolve()
root=Path(tempfile.mkdtemp(dir='build',prefix='fs-check-')).resolve()
os.chdir(root)
print(root)
disk=Path("fixture.vhd")
with disk.open("xb") as f: f.truncate(32*1024**2)
sp.run([r"C:\platform-tools\mke2fs.exe","-q","-t","ext4","-O","^metadata_csum,^64bit","-F",str(disk)],env=dict(os.environ,MKE2FS_CONFIG=r'C:\platform-tools\mke2fs.conf'),check=True)
with disk.open('r+b') as f: f.write(b'conectix')
def cli(*args,fail=False):
 r=sp.run([exe,'--fs',disk,*args],stdout=sp.PIPE,stderr=sp.STDOUT,timeout=15)
 print(r.returncode,r.stdout[-195:])
 assert (r.returncode!=0)==fail
Path('sample').write_bytes(bytes(range(256))*1200)
cli('--import','sample','/sample')
cli('--copy','/sample','/other')
Path('old').write_bytes(b'keep')
cli('--import','old','/sample',fail=True)
cli('--copy','/other','/sample',fail=True)
cli('--export','/sample','out')
assert Path('sample').read_bytes()==Path('out').read_bytes()
cli('--export','/other','old')
assert Path('sample').read_bytes()==Path('old').read_bytes()
with open('old','rb') as locked:
 cli('--export','/sample','old',fail=True)
 assert locked.read()==Path('sample').read_bytes()
assert not list(root.glob('.vee-*'))
cli('--import','missing','/absent',fail=True)
Path("folder").mkdir()
Path("empty").mkdir()
cli('--import','empty','/empty')
sp.run(["powershell.exe","-NoProfile","-Command","New-Item -ItemType Junction -Path folder/link -Target (Resolve-Path empty).Path | Out-Null"],check=True)
try:
 cli('--import','folder','/folder',fail=True)
finally:
 os.rmdir("folder/link")
print('PASS')
disk.unlink()
