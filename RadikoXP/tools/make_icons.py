#!/usr/bin/env python3
"""アイコンとツール バー画像を生成する (Windows XP のアイコン ガイドラインに準拠)。

- アプリ アイコン: 48/32/16 px x 32bit(アルファ)/8bit/4bit の 9 枚 ([ICO] Icon Sizes / Color Depth)
- 作風: 光源は左上、グラデーション、輪郭線、ドロップ シャドウ (135 度・距離 2・サイズ 2・黒 75%)、
  要素は 3 つまで、文字を使わない ([ICO] Icon Style Characteristics, Step 1)
- ツール バー: 16/24 px、影なし、通常とホット (レベル 0.75 で彩度を上げる) ([ICO] Toolbar Creation)
出力: res/ フォルダー
"""
import os
import struct
import sys
from PIL import Image, ImageDraw, ImageFilter, ImageChops

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "res")
SS = 8  # スーパーサンプリング倍率

# Windows XP アイコンの主要色 ([VG] Icon colors)
BLUE_D, BLUE, BLUE_L = (0, 51, 153), (0, 102, 204), (153, 204, 255)
YELLOW, ORANGE = (255, 204, 0), (255, 153, 51)
GREEN_D, GREEN, GREEN_L = (0, 102, 0), (51, 153, 51), (153, 255, 102)
RED, RED_D = (255, 51, 0), (153, 0, 0)
GRAY_D, GRAY, GRAY_L = (64, 64, 64), (128, 128, 128), (220, 220, 220)
WHITE, BLACK = (255, 255, 255), (0, 0, 0)


def grad(size, c1, c2, vertical=True):
    """左上 (明) → 右下 (暗) のグラデーション"""
    w, h = size
    img = Image.new("RGBA", size)
    px = img.load()
    for y in range(h):
        for x in range(w):
            t = (y / max(1, h - 1)) if vertical else ((x + y) / max(1, w + h - 2))
            px[x, y] = tuple(int(c1[i] + (c2[i] - c1[i]) * t) for i in range(3)) + (255,)
    return img


def shape_fill(canvas, mask, c1, c2, vertical=False):
    g = grad(canvas.size, c1, c2, vertical)
    canvas.paste(g, (0, 0), mask)


def outline(canvas, mask, color, width):
    """マスクの縁に輪郭線"""
    m = mask.filter(ImageFilter.MaxFilter(width * 2 + 1))
    ring = ImageChops.subtract(m, mask)
    layer = Image.new("RGBA", canvas.size, color + (255,))
    canvas.paste(layer, (0, 0), ring)


def new(n):
    return Image.new("RGBA", (n * SS, n * SS), (0, 0, 0, 0))


def finish(img, n, shadow):
    """縮小し、必要なら XP 形式のドロップ シャドウ (135 度・距離 2・サイズ 2・黒 75%) を付ける"""
    small = img.resize((n, n), Image.LANCZOS)
    if not shadow:
        return small
    a = small.split()[3]
    sh = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    dist = 2 if n >= 32 else 1
    blur = 2 if n >= 32 else 1
    sa = a.point(lambda v: int(v * 0.75))
    sh.paste((0, 0, 0, 255), (dist, dist), sa)
    sh = sh.filter(ImageFilter.GaussianBlur(blur / 2))
    out = Image.alpha_composite(sh, small)
    return out


# ---------- アイコンの図柄 ----------

def draw_radio(n, shadow=True):
    """ラジオ: 本体・スピーカー・アンテナの 3 要素"""
    s = n * SS
    img = new(n)
    d = ImageDraw.Draw(img)
    m = 0.06 * s
    # アンテナ (右上へ斜め)
    ant = Image.new("L", img.size, 0)
    ad = ImageDraw.Draw(ant)
    ad.line([(0.62 * s, 0.38 * s), (0.86 * s, 0.10 * s)], fill=255, width=int(0.06 * s))
    ad.ellipse([0.80 * s, 0.04 * s, 0.94 * s, 0.18 * s], fill=255)
    shape_fill(img, ant, GRAY_L, GRAY, vertical=False)
    outline(img, ant, GRAY_D, max(1, SS // 2))
    # 本体 (角の丸い箱、青のグラデーション)
    body = Image.new("L", img.size, 0)
    bd = ImageDraw.Draw(body)
    bd.rounded_rectangle([m, 0.34 * s, s - m, s - m * 1.6], radius=0.12 * s, fill=255)
    shape_fill(img, body, BLUE_L, BLUE, vertical=True)
    outline(img, body, BLUE_D, max(1, SS // 2))
    # スピーカー (左) と目盛り窓 (右、黄色)
    sp = Image.new("L", img.size, 0)
    sd = ImageDraw.Draw(sp)
    sd.ellipse([0.16 * s, 0.47 * s, 0.50 * s, 0.81 * s], fill=255)
    shape_fill(img, sp, GRAY, GRAY_D, vertical=False)
    outline(img, sp, BLUE_D, max(1, SS // 3))
    if n >= 32:
        for r in (0.11, 0.06):
            d.ellipse([0.33 * s - r * s, 0.64 * s - r * s, 0.33 * s + r * s, 0.64 * s + r * s],
                      outline=(40, 40, 40, 255), width=max(1, SS // 2))
    win = Image.new("L", img.size, 0)
    wd = ImageDraw.Draw(win)
    wd.rounded_rectangle([0.58 * s, 0.50 * s, 0.84 * s, 0.66 * s], radius=0.03 * s, fill=255)
    shape_fill(img, win, (255, 255, 204), YELLOW, vertical=True)
    outline(img, win, (153, 102, 0), max(1, SS // 3))
    # 光沢 (左上の光源)
    gl = Image.new("L", img.size, 0)
    ImageDraw.Draw(gl).rounded_rectangle([m * 1.6, 0.37 * s, s * 0.6, 0.43 * s], radius=0.03 * s, fill=110)
    img.paste((255, 255, 255, 255), (0, 0), gl)
    return finish(img, n, shadow)


def draw_clock(n, shadow=True):
    s = n * SS
    img = new(n)
    face = Image.new("L", img.size, 0)
    ImageDraw.Draw(face).ellipse([0.08 * s, 0.08 * s, 0.92 * s, 0.92 * s], fill=255)
    shape_fill(img, face, BLUE_L, BLUE, vertical=True)
    outline(img, face, BLUE_D, max(1, SS // 2))
    inner = Image.new("L", img.size, 0)
    ImageDraw.Draw(inner).ellipse([0.2 * s, 0.2 * s, 0.8 * s, 0.8 * s], fill=255)
    shape_fill(img, inner, WHITE, GRAY_L, vertical=True)
    d = ImageDraw.Draw(img)
    w = max(2, int(0.07 * s))
    d.line([(0.5 * s, 0.5 * s), (0.5 * s, 0.28 * s)], fill=BLACK + (255,), width=w)
    d.line([(0.5 * s, 0.5 * s), (0.68 * s, 0.58 * s)], fill=BLACK + (255,), width=w)
    return finish(img, n, shadow)


def draw_station(n, shadow=True):
    """放送局: 電波塔と電波"""
    s = n * SS
    img = new(n)
    tower = Image.new("L", img.size, 0)
    td = ImageDraw.Draw(tower)
    td.polygon([(0.5 * s, 0.22 * s), (0.30 * s, 0.94 * s), (0.70 * s, 0.94 * s)], fill=255)
    shape_fill(img, tower, (255, 153, 102), RED, vertical=False)
    outline(img, tower, RED_D, max(1, SS // 2))
    d = ImageDraw.Draw(img)
    w = max(2, int(0.07 * s))
    for r in (0.16, 0.30):
        box = [0.5 * s - r * s, 0.24 * s - r * s, 0.5 * s + r * s, 0.24 * s + r * s]
        d.arc(box, 200, 340, fill=BLUE + (255,), width=w)
    d.ellipse([0.42 * s, 0.16 * s, 0.58 * s, 0.32 * s], fill=YELLOW + (255,), outline=(153, 102, 0, 255), width=max(1, SS // 2))
    return finish(img, n, shadow)


def draw_calendar(n, shadow=True):
    s = n * SS
    img = new(n)
    page = Image.new("L", img.size, 0)
    ImageDraw.Draw(page).rounded_rectangle([0.12 * s, 0.14 * s, 0.88 * s, 0.9 * s], radius=0.06 * s, fill=255)
    shape_fill(img, page, WHITE, GRAY_L, vertical=True)
    top = Image.new("L", img.size, 0)
    ImageDraw.Draw(top).rounded_rectangle([0.12 * s, 0.14 * s, 0.88 * s, 0.38 * s], radius=0.06 * s, fill=255)
    shape_fill(img, top, (255, 102, 51), RED_D, vertical=True)
    outline(img, page, GRAY_D, max(1, SS // 2))
    d = ImageDraw.Draw(img)
    for row in range(2):
        for col in range(3):
            x = 0.24 * s + col * 0.2 * s
            y = 0.50 * s + row * 0.18 * s
            d.rectangle([x, y, x + 0.12 * s, y + 0.1 * s], fill=BLUE + (255,))
    return finish(img, n, shadow)


def draw_program(n, shadow=True, gray=False):
    """番組: 書類と音符"""
    s = n * SS
    img = new(n)
    page = Image.new("L", img.size, 0)
    ImageDraw.Draw(page).polygon([(0.18 * s, 0.06 * s), (0.66 * s, 0.06 * s), (0.84 * s, 0.24 * s),
                                  (0.84 * s, 0.94 * s), (0.18 * s, 0.94 * s)], fill=255)
    shape_fill(img, page, WHITE, (235, 235, 228), vertical=True)
    outline(img, page, GRAY_D if not gray else GRAY, max(1, SS // 2))
    d = ImageDraw.Draw(img)
    note = BLUE if not gray else GRAY
    d.ellipse([0.30 * s, 0.62 * s, 0.50 * s, 0.80 * s], fill=note + (255,))
    d.line([(0.48 * s, 0.70 * s), (0.48 * s, 0.30 * s)], fill=note + (255,), width=max(2, int(0.07 * s)))
    d.line([(0.48 * s, 0.30 * s), (0.66 * s, 0.38 * s)], fill=note + (255,), width=max(2, int(0.07 * s)))
    return finish(img, n, shadow)


def draw_playing(n, shadow=True):
    """再生中: スピーカーと音波"""
    s = n * SS
    img = new(n)
    sp = Image.new("L", img.size, 0)
    ImageDraw.Draw(sp).polygon([(0.08 * s, 0.38 * s), (0.28 * s, 0.38 * s), (0.52 * s, 0.14 * s),
                                (0.52 * s, 0.86 * s), (0.28 * s, 0.62 * s), (0.08 * s, 0.62 * s)], fill=255)
    shape_fill(img, sp, GRAY_L, GRAY_D, vertical=False)
    outline(img, sp, BLACK, max(1, SS // 2))
    d = ImageDraw.Draw(img)
    w = max(2, int(0.07 * s))
    for r in (0.16, 0.30):
        d.arc([0.52 * s - r * s, 0.5 * s - r * s, 0.52 * s + r * s, 0.5 * s + r * s], 300, 60, fill=GREEN + (255,), width=w)
    return finish(img, n, shadow)


# ---------- ツール バー (影なし、正面) ----------

def tb_play(n):
    s = n * SS
    img = new(n)
    m = Image.new("L", img.size, 0)
    ImageDraw.Draw(m).polygon([(0.22 * s, 0.12 * s), (0.86 * s, 0.5 * s), (0.22 * s, 0.88 * s)], fill=255)
    shape_fill(img, m, GREEN_L, GREEN, vertical=True)
    outline(img, m, GREEN_D, max(1, SS // 2))
    return img.resize((n, n), Image.LANCZOS)


def tb_pause(n):
    s = n * SS
    img = new(n)
    m = Image.new("L", img.size, 0)
    md = ImageDraw.Draw(m)
    md.rectangle([0.18 * s, 0.14 * s, 0.42 * s, 0.86 * s], fill=255)
    md.rectangle([0.58 * s, 0.14 * s, 0.82 * s, 0.86 * s], fill=255)
    shape_fill(img, m, BLUE_L, BLUE, vertical=True)
    outline(img, m, BLUE_D, max(1, SS // 2))
    return img.resize((n, n), Image.LANCZOS)


def tb_stop(n):
    s = n * SS
    img = new(n)
    m = Image.new("L", img.size, 0)
    ImageDraw.Draw(m).rectangle([0.18 * s, 0.18 * s, 0.82 * s, 0.82 * s], fill=255)
    shape_fill(img, m, BLUE_L, BLUE, vertical=True)
    outline(img, m, BLUE_D, max(1, SS // 2))
    return img.resize((n, n), Image.LANCZOS)


def tb_refresh(n):
    s = n * SS
    img = new(n)
    m = Image.new("L", img.size, 0)
    md = ImageDraw.Draw(m)
    w = int(0.16 * s)
    md.arc([0.14 * s, 0.14 * s, 0.86 * s, 0.86 * s], 200, 20, fill=255, width=w)
    md.arc([0.14 * s, 0.14 * s, 0.86 * s, 0.86 * s], 20, 200, fill=255, width=w)
    # 矢じり 2 つ
    md.polygon([(0.70 * s, 0.02 * s), (0.98 * s, 0.30 * s), (0.62 * s, 0.38 * s)], fill=255)
    md.polygon([(0.30 * s, 0.98 * s), (0.02 * s, 0.70 * s), (0.38 * s, 0.62 * s)], fill=255)
    # 中央の切れ目
    cut = Image.new("L", img.size, 0)
    ImageDraw.Draw(cut).polygon([(0.5 * s, 0.5 * s), (1.0 * s, 0.32 * s), (1.0 * s, 0.5 * s)], fill=255)
    ImageDraw.Draw(cut).polygon([(0.5 * s, 0.5 * s), (0.0 * s, 0.68 * s), (0.0 * s, 0.5 * s)], fill=255)
    m = ImageChops.subtract(m, cut)
    shape_fill(img, m, GREEN_L, GREEN, vertical=True)
    outline(img, m, GREEN_D, max(1, SS // 2))
    return img.resize((n, n), Image.LANCZOS)


def tb_properties(n):
    """プロパティ: 書類とチェック (Windows の標準イメージに近い形)"""
    s = n * SS
    img = new(n)
    page = Image.new("L", img.size, 0)
    ImageDraw.Draw(page).rectangle([0.16 * s, 0.06 * s, 0.84 * s, 0.94 * s], fill=255)
    shape_fill(img, page, WHITE, (235, 235, 228), vertical=True)
    outline(img, page, GRAY_D, max(1, SS // 2))
    d = ImageDraw.Draw(img)
    for i in range(3):
        y = 0.28 * s + i * 0.2 * s
        d.rectangle([0.30 * s, y, 0.40 * s, y + 0.08 * s], fill=BLUE + (255,))
        d.rectangle([0.46 * s, y, 0.72 * s, y + 0.08 * s], fill=GRAY + (255,))
    return img.resize((n, n), Image.LANCZOS)


def hot(img):
    """ホット状態: レベルの中間値 0.75 (彩度・明るさを上げる)"""
    r, g, b, a = img.split()
    lut = [min(255, int(255 * ((v / 255) ** 0.75))) for v in range(256)]
    return Image.merge("RGBA", (r.point(lut), g.point(lut), b.point(lut), a))


# ---------- 書き出し ----------

def bmp32(img):
    """32bpp (アルファ付き、ボトムアップ) の BMP"""
    w, h = img.size
    px = img.load()
    data = bytearray()
    for y in range(h - 1, -1, -1):
        for x in range(w):
            r, g, b, a = px[x, y]
            data += bytes((b, g, r, a))
    hdr = struct.pack("<IiiHHIIiiII", 40, w, h, 1, 32, 0, len(data), 2835, 2835, 0, 0)
    fh = struct.pack("<2sIHHI", b"BM", 14 + 40 + len(data), 0, 0, 14 + 40)
    return fh + hdr + bytes(data)


def strip(images):
    w = sum(i.size[0] for i in images)
    h = images[0].size[1]
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    x = 0
    for i in images:
        out.paste(i, (x, 0))
        x += i.size[0]
    return out


WIN16 = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128), (0, 128, 128), (192, 192, 192),
         (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]


def ico_entry(img, bpp):
    """BMP 形式のアイコン画像 (XP は PNG 形式のアイコンを読めない)"""
    w, h = img.size
    rgba = img.load()
    mask_row = ((w + 31) // 32) * 4
    and_mask = bytearray()
    for y in range(h - 1, -1, -1):
        row = bytearray(mask_row)
        for x in range(w):
            if rgba[x, y][3] < 128:
                row[x // 8] |= 0x80 >> (x % 8)
        and_mask += row
    if bpp == 32:
        xor = bytearray()
        for y in range(h - 1, -1, -1):
            for x in range(w):
                r, g, b, a = rgba[x, y]
                xor += bytes((b, g, r, a))
        palette = b""
    else:
        flat = Image.new("RGB", (w, h), (255, 0, 255))
        flat.paste(img, (0, 0), img.split()[3].point(lambda v: 255 if v >= 128 else 0))
        if bpp == 8:
            q = flat.quantize(colors=256, method=Image.MEDIANCUT)
            pal = q.getpalette()[:256 * 3]
            pal += [0] * (256 * 3 - len(pal))
        else:
            pimg = Image.new("P", (1, 1))
            flatpal = []
            for c in WIN16:
                flatpal += list(c)
            pimg.putpalette(flatpal + [0] * (768 - len(flatpal)))
            q = flat.quantize(palette=pimg, dither=Image.Dither.NONE)
            pal = flatpal
        ncol = 256 if bpp == 8 else 16
        palette = bytearray()
        for i in range(ncol):
            palette += bytes((pal[i * 3 + 2], pal[i * 3 + 1], pal[i * 3], 0))
        qp = q.load()
        row_bytes = ((w * bpp + 31) // 32) * 4
        xor = bytearray()
        for y in range(h - 1, -1, -1):
            row = bytearray(row_bytes)
            for x in range(w):
                v = qp[x, y]
                if bpp == 8:
                    row[x] = v
                else:
                    row[x // 2] |= (v & 15) << (4 if x % 2 == 0 else 0)
            xor += row
    hdr = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, bpp, 0, len(xor) + len(and_mask), 0, 0, 0, 0)
    return hdr + bytes(palette) + bytes(xor) + bytes(and_mask)


def write_ico(path, images):
    """images: [(img, bpp)] を 4bit → 8bit → 32bit の順に並べる ([ICO] Step 5)"""
    entries = [(img, bpp, ico_entry(img, bpp)) for img, bpp in images]
    out = struct.pack("<HHH", 0, 1, len(entries))
    offset = 6 + 16 * len(entries)
    for img, bpp, data in entries:
        w, h = img.size
        ncol = 16 if bpp == 4 else 0
        out += struct.pack("<BBBBHHII", w % 256, h % 256, ncol, 0, 1, bpp, len(data), offset)
        offset += len(data)
    for _, _, data in entries:
        out += data
    with open(path, "wb") as f:
        f.write(out)


def main():
    os.makedirs(OUT, exist_ok=True)
    app = {n: draw_radio(n) for n in (48, 32, 16)}
    images = []
    for bpp in (4, 8, 32):
        for n in (48, 32, 16):
            images.append((app[n], bpp))
    write_ico(os.path.join(OUT, "app.ico"), images)
    for n in (48, 32, 16):
        app[n].save(os.path.join(OUT, f"preview_app{n}.png"))

    # ツリー・一覧用 16x16: 0 ライブ, 1 タイムフリー, 2 局, 3 日付, 4 番組, 5 再生中, 6 聴けない番組
    small = [draw_radio(16), draw_clock(16), draw_station(16), draw_calendar(16), draw_program(16),
             draw_playing(16), draw_program(16, gray=True)]
    st = strip(small)
    open(os.path.join(OUT, "smallicons.bmp"), "wb").write(bmp32(st))
    st.resize((st.size[0] * 4, st.size[1] * 4), Image.NEAREST).save(os.path.join(OUT, "preview_small.png"))

    # ツール バー: 0 再生, 1 一時停止, 2 停止, 3 最新の情報に更新, 4 プロパティ
    for n in (16, 24):
        tb = [tb_play(n), tb_pause(n), tb_stop(n), tb_refresh(n), tb_properties(n)]
        normal = strip(tb)
        open(os.path.join(OUT, f"toolbar{n}.bmp"), "wb").write(bmp32(normal))
        open(os.path.join(OUT, f"toolbar{n}_hot.bmp"), "wb").write(bmp32(strip([hot(i) for i in tb])))
        normal.resize((normal.size[0] * 4, normal.size[1] * 4), Image.NEAREST).save(os.path.join(OUT, f"preview_toolbar{n}.png"))
    print("icons written to", os.path.abspath(OUT))


if __name__ == "__main__":
    main()
