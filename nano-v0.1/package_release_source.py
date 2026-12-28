"""Bundle adaptation sources and pinned, patched upstream sources; no game ROMs."""
from pathlib import Path
import subprocess
import zipfile

ROOT=Path(__file__).resolve().parent.parent
UP=ROOT/"upstream-patched"
out=ROOT/"release-assets"/"BRICK-PRO-NANO-J2ME-v0.1.1-source.zip"
def files(root,*paths):
    raw=subprocess.check_output(["git","-C",str(root),"ls-files","-z","--",*paths])
    return [p.decode("utf-8") for p in raw.split(bytes([0])) if p]
# Keep build source, application code, data definitions and required license notices.
up_paths=files(UP,"CMakeLists.txt","LICENSE","README.md","README.zh-CN.md",
    "apps","cmake","include","src","data","tools",
    "docs/LICENSE","docs/licenses","docs/FONT_LICENSES.md","docs/CODEC_PROVENANCE.md",
    "docs/M4V_TABLE_PROVENANCE.md","docs/AMR_DATA_LICENSES.md","docs/SYSTEM_AMR.md",
    "docs/notes/2026-11-12-amr-independent-implementation.md",
    "docs/notes/2026-11-12-mpeg4-independent-implementation.md")
up_paths += ["src/port/libretro/brick_menu.inc","src/port/libretro/brick_font.h"]
adapter=files(ROOT,"nano-v0.1",".github/workflows/nano-v01-build.yml",".github/workflows/nano-v011-release.yml")
excluded={".jar",".jad",".apk",".ipa",".so",".dll",".exe",".o",".a",".zip",".7z",".rar",
          ".mp3",".wav",".mid",".midi",".ogg",".flac",".mp4",".gba",".nds",".gb",".gbc"}
with zipfile.ZipFile(out,"w",zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for root,prefix,paths in [(ROOT,"",adapter),(UP,"upstream-patched/",up_paths)]:
        for rel in sorted(set(paths)):
            p=root/rel
            if p.is_file() and p.suffix.lower() not in excluded:
                z.write(p,prefix+rel)
    revision=subprocess.check_output(["git","-C",str(UP),"rev-parse","HEAD"],text=True).strip()
    z.writestr("upstream-patched/UPSTREAM_REVISION.txt",
               chr(10).join(["nano_j2me v0.6.4", "Upstream commit: "+revision, "BRICK adaptation already applied. See nano-v0.1/AI-HANDOFF.md.", ""]))
with zipfile.ZipFile(out) as z:
    required={"nano-v0.1/AI-HANDOFF.md","nano-v0.1/adapter/patch_upstream.py",
              "nano-v0.1/adapter/brick_menu.inc","upstream-patched/src/port/libretro/nj_port_libretro.c",
              "upstream-patched/src/port/libretro/brick_menu.inc","upstream-patched/LICENSE"}
    assert required.issubset(z.namelist())
    assert z.testzip() is None
    print("Verified source bundle:",len(z.namelist()),"files,",out.stat().st_size,"bytes.")
