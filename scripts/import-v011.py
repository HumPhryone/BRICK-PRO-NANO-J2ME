"""Import the exact verified source archive into this independent repository."""
from pathlib import Path, PurePosixPath
import sys, zipfile, stat, shutil

root = Path(__file__).resolve().parent.parent
assert not (root / "upstream-patched").exists(), "Source already imported"
with zipfile.ZipFile(sys.argv[1]) as z:
    assert z.testzip() is None
    for f in z.infolist():
        p = PurePosixPath(f.filename)
        if p.is_absolute() or ".." in p.parts or "\\" in f.filename:
            raise ValueError(f.filename)
        if p.parts[0] not in ("nano-v0.1", "upstream-patched"):
            # Old repository workflows are deliberately not migrated.
            continue
        target = root.joinpath(*p.parts)
        mode = f.external_attr >> 16
        if stat.S_ISLNK(mode):
            raise ValueError("Unexpected symlink: " + f.filename)
        if f.is_dir():
            target.mkdir(parents=True, exist_ok=True)
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(z.read(f))
        if mode & 0o111:
            target.chmod(0o755)
        else:
            target.chmod(0o644)

for p in ("upstream-patched/CMakeLists.txt", "upstream-patched/LICENSE",
          "upstream-patched/src/port/libretro/brick_menu.inc",
          "upstream-patched/src/port/libretro/nj_port_libretro.c",
          "nano-v0.1/adapter/test_menu.c", "nano-v0.1/build_package.py",
          "nano-v0.1/tf-overlay/Emus/JAVA_NANO/launch.sh"):
    assert (root / p).is_file(), p
shutil.copyfile(root/"upstream-patched/LICENSE", root/"LICENSE")
test = root/"nano-v0.1/adapter/test_menu.c"
data = test.read_text()
assert '#include "brick_menu.inc"' in data
test.write_text(data.replace('#include "brick_menu.inc"', '#include "../../upstream-patched/src/port/libretro/brick_menu.inc"'))
(root/"nano-v0.1/AI-HANDOFF.md").write_text("# 开发交接\n\n请阅读仓库根目录的 [AI-HANDOFF.md](../AI-HANDOFF.md)。main 分支中的 upstream-patched/ 是正式编译来源。\n", encoding="utf-8")
# Preserve provenance and legacy patch files; main compiles directly from the imported source.
print("Imported", sum(1 for p in (root/"upstream-patched").rglob("*") if p.is_file()), "core source/data files.")
