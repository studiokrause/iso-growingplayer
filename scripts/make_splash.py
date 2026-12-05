# Sklada ekran powitalny res/splash.png (1000x420):
#   art/splash_art.jpg   - grafika z Magnific (operatorka powtorek w sluchawce z mikrofonem, za oknem mecz),
#   docs/screenshot.png  - zrzut programu wstawiany w ekran monitora (z perspektywa),
#   res/icon.png         - ikona w prawym gornym rogu; numer wersji z CMakeLists.txt.
# Uklad napisow jest wspolny dla programow z serii (wzorzec: splash ISO Recordera) - zmieniaj go tylko razem:
#   ciemna lewa strona; tytul 45 px od x=42 (linia bazowa 186); kreska 22 px w kolorze programu i numer wersji;
#   na dole po lewej "MIT LICENSED" i cztery szare wiersze, po prawej haslo rozstrzelonymi literami;
#   ikona 42 px w prawym gornym rogu (918, 25).
# Uzycie:  python scripts\make_splash.py      (wymaga Pillow i numpy)
import os
import shutil
import re

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SIZE = (1000, 420)
SS = 3  # nadprobkowanie
# rogi ekranu monitora na grafice art/splash_art.jpg: lewy gorny, prawy gorny, prawy dolny, lewy dolny
SCREEN = [(959.1, 307.6), (1431.1, 331.8), (1447.0, 641.7), (978.8, 708.3)]
SHIFT = 70               # przesuniecie grafiki w prawo (miejsce na tytul), w pikselach wyniku
ACCENT = (31, 174, 82)   # kreska przy numerze wersji: zielen przycisku PLAY (w ISO Recorderze czerwien nagrywania)
LEFT = 42                # lewy margines napisow


def path(*p):
    return os.path.join(ROOT, *p)


def perspective(src_size, quad):
    """Wspolczynniki dla Image.transform: punkt wyniku (w czworokacie) -> punkt zrzutu."""
    w, h = src_size
    rows, rhs = [], []
    for (x, y), (u, v) in zip(quad, [(0, 0), (w, 0), (w, h), (0, h)]):
        rows.append([x, y, 1, 0, 0, 0, -u * x, -u * y])
        rows.append([0, 0, 0, x, y, 1, -v * x, -v * y])
        rhs += [u, v]
    return np.linalg.solve(np.array(rows, float), np.array(rhs, float)).tolist()


def with_screen(art, shot):
    """Zrzut programu na ekranie monitora (rysowany w dwukrotnej skali dla gladkich krawedzi)."""
    big = art.resize((art.width * 2, art.height * 2), Image.LANCZOS)
    quad = [(x * 2, y * 2) for x, y in SCREEN]
    shot = shot.resize((shot.width * 3 // 4, shot.height * 3 // 4), Image.LANCZOS)
    shot = shot.point(lambda v: int(v * 0.96))
    coeffs = perspective(shot.size, quad)
    warped = shot.transform(big.size, Image.PERSPECTIVE, coeffs, Image.BICUBIC)
    mask = Image.new('L', big.size, 0)
    ImageDraw.Draw(mask).polygon(quad, fill=255)
    big.paste(warped, (0, 0), mask)
    return big


def font(bold, px):
    return ImageFont.truetype(r'C:\Windows\Fonts\%s' % ('arialbd.ttf' if bold else 'arial.ttf'), round(px * SS))


def spaced(draw, xy, text, f, fill, spacing):
    x, y = xy[0] * SS, xy[1] * SS
    for ch in text:
        draw.text((x, y), ch, font=f, fill=fill, anchor='ls')
        x += f.getlength(ch) + spacing * SS
    return x / SS


def width(text, f, spacing):
    return (sum(f.getlength(c) for c in text) + spacing * SS * (len(text) - 1)) / SS


def slanted(draw, x0, y0, x1, y1, skew, fill):
    """Rownoleglobok jak w belkach telewizyjnych (gorna krawedz przesunieta w prawo o skew)."""
    draw.polygon([((x0 + skew) * SS, y0 * SS), ((x1 + skew) * SS, y0 * SS), (x1 * SS, y1 * SS), (x0 * SS, y1 * SS)], fill=fill)


def main():
    cmake = open(path('CMakeLists.txt'), encoding='utf-8').read()
    version = re.search(r'APP_VERSION_SHORT "([0-9.]+)"', cmake).group(1)

    art = Image.open(path('art', 'splash_art.jpg')).convert('RGB')
    img = with_screen(art, Image.open(path('docs', 'screenshot.png')).convert('RGB'))
    # kadr 1000x420 ze srodka wysokosci
    h = round(img.width * SIZE[1] / SIZE[0])
    top = (img.height - h) // 2
    img = img.crop((0, top, img.width, top + h)).resize((SIZE[0] * SS, SIZE[1] * SS), Image.LANCZOS).convert('RGBA')

    # grafika w prawo; powstaly pas po lewej to odbicie krawedzi (i tak ginie w przyciemnieniu)
    shift = SHIFT * SS
    canvas = Image.new('RGBA', img.size)
    canvas.paste(img.crop((0, 0, shift, img.height)).transpose(Image.FLIP_LEFT_RIGHT), (0, 0))
    canvas.paste(img.crop((0, 0, img.width - shift, img.height)), (shift, 0))
    img = canvas

    # ciemna lewa strona i dol - jak w splashu ISO Recordera
    x = np.linspace(0, SIZE[0], img.width)
    y = np.linspace(0, SIZE[1], img.height)
    left = np.interp(x, [0, 210, 330, 420, 480], [0.94, 0.87, 0.70, 0.36, 0.0])
    low = np.interp(y, [290, 360, 420], [0.0, 0.50, 0.68])
    alpha = 1.0 - (1.0 - left[None, :]) * (1.0 - low[:, None])
    img.paste(Image.new('RGB', img.size, (3, 6, 10)), (0, 0), Image.fromarray((alpha * 255).astype(np.uint8), 'L'))

    layer = Image.new('RGBA', img.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)

    def text(x, baseline, s, bold, px, fill):
        d.text((x * SS, baseline * SS), s, font=font(bold, px), fill=fill, anchor='ls')

    # tytul, podtytul, kreska i numer wersji
    text(LEFT, 186, 'ISO GrowingPlayer', True, 45, (255, 255, 255, 255))
    spaced(d, (LEFT + 1, 209), 'INSTANT REPLAY FROM GROWING FILES', font(True, 11), (196, 202, 210, 255), 1.9)
    d.rectangle([LEFT * SS, 231 * SS, (LEFT + 22) * SS - 1, round(233.5 * SS) - 1], fill=ACCENT + (255,))
    text(73, 240, version, True, 21, (255, 255, 255, 255))

    # dol po lewej: licencja i opis
    spaced(d, (LEFT, 353.5), 'MIT LICENSED', font(True, 9), (228, 231, 235, 255), 1.1)
    small = font(True, 6)
    for i, line in enumerate(['ISO GROWINGPLAYER %s — THE PLAYBACK COMPANION OF ISO RECORDER' % version,
                              'TWO PLAYERS · LIVE BUFFER · A/B · MARKER PLAYLIST · SLOW MOTION',
                              'MP4 · MOV · MKV · MPEG-TS • H.264 · H.265 · AV1 · PRORES • NDI OUTPUTS',
                              'OSC • MIDI']):
        spaced(d, (LEFT, 366.5 + 9.5 * i), line, small, (108, 114, 122, 255), 0.3)
    # dol po prawej: haslo
    corner = 'LIVE EVENT REPLAY'
    f = font(True, 7.5)
    spaced(d, (958 - width(corner, f, 2.0), 393), corner, f, (205, 210, 216, 255), 2.0)

    # znak "REPLAY" po lewej, na wysokosci ikony
    slanted(d, LEFT, 34, LEFT + 86, 58, 5, (206, 32, 40, 245))
    d.ellipse([(LEFT + 12) * SS, 42 * SS, (LEFT + 20) * SS, 50 * SS], fill=(255, 255, 255, 255))
    spaced(d, (LEFT + 27, 50.2), 'REPLAY', font(True, 11), (255, 255, 255, 255), 1.0)
    img = Image.alpha_composite(img, layer)

    icon = Image.open(path('res', 'icon.png')).convert('RGBA').resize((42 * SS, 42 * SS), Image.LANCZOS)
    round_mask = Image.new('L', icon.size, 0)
    ImageDraw.Draw(round_mask).rounded_rectangle([0, 0, icon.width - 1, icon.height - 1], 6 * SS, fill=255)
    img.paste(icon, (918 * SS, 25 * SS), Image.composite(icon.getchannel('A'), Image.new('L', icon.size, 0), round_mask))

    img.convert('RGB').resize(SIZE, Image.LANCZOS).save(path('res', 'splash.png'), optimize=True)
    shutil.copyfile(path('res', 'splash.png'), path('docs', 'splash.png'))     # ten sam obraz na gorze README
    print('res/splash.png', SIZE, 'version', version)


if __name__ == '__main__':
    main()
