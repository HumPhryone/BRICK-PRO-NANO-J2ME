from pathlib import Path
import sys, shutil, zipfile, re, struct
base=Path(__file__).resolve().parent
up=Path(sys.argv[1])
dist=up/'build/libretro-dist/linux-aarch64'
overlay=base/'tf-overlay'
dst=overlay/'Apps/BRICK-PRO-NANO-J2ME'
core=dist/'nano_j2me_libretro.so'
assert core.exists(),core
b=core.read_bytes()
assert b[:6]==b'\x7fELF\x02\x01' and struct.unpack_from('<H',b,18)[0]==183, 'not AArch64 ELF64'
versions=[tuple(map(int,v.split(b'.'))) for v in re.findall(rb'GLIBC_([0-9]+\.[0-9]+)',b)]
assert not versions or max(versions)<=(2,17), max(versions)
shutil.copyfile(core,dst/'nano_j2me_brick_libretro.so')
licenses=dst/'licenses'
licenses.mkdir(exist_ok=True)
for f in dist.rglob('*'):
    if f.is_file() and f.suffix not in ('.so','.info'):
        t=licenses/f.relative_to(dist); t.parent.mkdir(parents=True,exist_ok=True); shutil.copyfile(f,t)
shutil.copyfile(base/'adapter/OFL-NotoSansSC.txt',licenses/'OFL-NotoSansSC.txt')
shutil.copyfile(base/'README.zh-CN.md',dst/'README.zh-CN.md')
# Normalize shell scripts to LF. Never include any old v0.5.1 path or ROM.
with zipfile.ZipFile('BRICK-PRO-NANO-J2ME-v0.1.1.zip','w',zipfile.ZIP_DEFLATED) as z:
    for f in sorted(overlay.rglob('*')):
        if f.is_file():
            name=f.relative_to(overlay).as_posix()
            assert name.startswith(('Emus/JAVA_NANO/','Apps/BRICK-PRO-NANO-J2ME/')),name
            data=f.read_bytes()
            if f.suffix=='.sh':data=data.replace(b'\r\n',b'\n')
            zi=zipfile.ZipInfo(name)
            zi.external_attr=(0o100755 if f.suffix in ('.sh','.so') else 0o100644)<<16
            zi.compress_type=zipfile.ZIP_DEFLATED
            z.writestr(zi,data)
print("Verified ARM64 ELF, glibc baseline, isolated ZIP paths.")

with zipfile.ZipFile('BRICK-PRO-NANO-J2ME-v0.1.1-update.zip','w',zipfile.ZIP_DEFLATED) as z:
    for name in ('Apps/BRICK-PRO-NANO-J2ME/nano_j2me_brick_libretro.so','Apps/BRICK-PRO-NANO-J2ME/README.zh-CN.md','Emus/JAVA_NANO/launch.sh'):
        f=overlay/name
        data=f.read_bytes()
        if f.suffix=='.sh': data=data.replace(b'\r\n',b'\n')
        zi=zipfile.ZipInfo(name)
        zi.external_attr=(0o100755 if f.suffix in ('.sh','.so') else 0o100644)<<16
        zi.compress_type=zipfile.ZIP_DEFLATED
        z.writestr(zi,data)
print('Verified isolated update ZIP.')
