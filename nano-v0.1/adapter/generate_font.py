"""Generate the active menu's 19px CJK/ASCII bitmap font. Noto Sans SC (SIL OFL)."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
import sys, hashlib
root=Path(__file__).resolve().parents[2]
active=root/'upstream-patched/src/port/libretro'
font_path=Path(sys.argv[1])
assert hashlib.sha256(font_path.read_bytes()).hexdigest()=="763146584cf0710223441356b4395e279021b0806c196614377a7a0174ae074a"
font=ImageFont.truetype(str(font_path),19)
chars=sorted(set(range(32,127))|{ord(c) for c in (active/'brick_menu.inc').read_text(encoding='utf-8') if ord(c)>127})
rows=['/* Bitmap glyphs from Noto Sans SC, SIL OFL 1.1; see OFL-NotoSansSC.txt. */','#define BR_FONT_W 24','#define BR_FONT_H 24','typedef struct { unsigned cp; unsigned advance; uint32_t rows[24]; } br_glyph;','static const br_glyph br_font[]={']
for c in chars:
    im=Image.new('L',(24,24));d=ImageDraw.Draw(im)
    d.text((0,1),chr(c),font=font,fill=255,anchor='lt')
    glyph=[sum(1<<x for x in range(24) if im.getpixel((x,y))>=85) for y in range(24)]
    advance=round(font.getlength(chr(c)))+1
    rows.append('{%d,%d,{%s}},'%(c,advance,','.join(hex(v) for v in glyph)))
rows.append('};')
(active/'brick_font.h').write_text('\n'.join(rows)+'\n',encoding='utf-8')
print(len(chars),'glyphs; active menu coverage verified')
