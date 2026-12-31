"""png/*.png → main/icons/*.c: круглые значки экрана «Игры» и обложки меню «Аркад».

    python pack.py [имя ...]
"""
import os, sys
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "../../main/icons")
ICON, COVER = 92, 248            # PIP_ICON_SIZE в pip_os.h и AR_COVER в arcade.h
ICONS = "arcade runner flight patrol race g2048 maze snake pong reaction simon".split()
COVERS = ("eggs pinball slimes bricks bubbles bombs moles "
          "slice vortex stack knives warp rocks bun hamster roll beads flask bridge").split()


def c565(r, g, b):
    return min(31, (r * 31 + 127) // 255) << 11 | min(63, (g * 63 + 127) // 255) << 5 | min(31, (b * 31 + 127) // 255)


def words(data):
    data += b"\0" * (-len(data) % 4)
    w = ["0x%x" % int.from_bytes(data[i:i + 4], "little") for i in range(0, len(data), 4)]
    return ",\n".join(",".join(w[i:i + 16]) for i in range(0, len(w), 16))


def icon(name):
    im = Image.open(f"{HERE}/png/{name}.png").convert("RGB").resize((ICON, ICON), Image.LANCZOS)
    m = Image.new("L", (ICON * 8, ICON * 8), 0)
    ImageDraw.Draw(m).ellipse((0, 0, ICON * 8 - 1, ICON * 8 - 1), fill=255)
    a = m.resize((ICON, ICON), Image.BOX).tobytes()
    rgb = im.tobytes()
    px = b"".join(c565(*rgb[i:i + 3]).to_bytes(2, "little") for i in range(0, len(rgb), 3))
    return f"""/* Собрано tools/icons/pack.py из png/{name}.png — руками не править */
#include "pip_os.h"

static const uint32_t px[] = {{
{words(px + a)}
}};
const lv_image_dsc_t icon_{name} = {{
    .header = {{ .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8,
                .w = {ICON}, .h = {ICON}, .stride = {ICON * 2} }},
    .data_size = {ICON * ICON * 3}, .data = (const uint8_t *)px,
}};
"""


def cover(name):
    im = Image.open(f"{HERE}/png/{name}.png").convert("RGB").resize((COVER, COVER), Image.LANCZOS)
    q = im.quantize(256, method=Image.Quantize.MEDIANCUT, kmeans=3, dither=Image.Dither.NONE)
    q = im.quantize(palette=q, dither=Image.Dither.FLOYDSTEINBERG)
    p = (q.getpalette() + [0] * 768)[:768]
    pal = b"".join(c565(*p[i:i + 3]).to_bytes(2, "little") for i in range(0, 768, 3))
    return f"""/* Собрано tools/icons/pack.py из png/{name}.png — руками не править */
#include "../apps/arcade/arcade.h"

static const uint32_t pal[] = {{
{words(pal)}
}};
static const uint32_t px[] = {{
{words(q.tobytes())}
}};
const ar_cover_t cover_{name} = {{ (const uint16_t *)pal, (const uint8_t *)px }};
"""


os.makedirs(OUT, exist_ok=True)
for n in (sys.argv[1:] or ICONS + COVERS) if __name__ == "__main__" else ():
    if n in ICONS:
        open(f"{OUT}/icon_{n}.c", "w").write(icon(n))
    if n in COVERS:
        open(f"{OUT}/cover_{n}.c", "w").write(cover(n))
