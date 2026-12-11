#!/usr/bin/env python3
"""Builds the images of the README and of docs/ (docs/media/) from a capture, and the videos made from its paths:

  python3 tools/showcase/readme_media.py --capture readme-6c395c6 [--baseline 00-baseline]

  docs/media/*.jpg, *.webp     the README's and the docs' images (committed: keep them small)
  captures/<capture>/reel.mp4  the showcase site's reel (the paths joined with cross-fades; the site's builder
                               re-encodes it)
  captures/readme-media/teaser.mp4   a short clip under 10 MB, to upload to GitHub by hand (drag it into the README's
                               editor on github.com: GitHub stores it and gives a URL that plays inline)

Re-run it after a new capture (e.g. when a feature changes the look) and commit docs/media.
"""
import argparse, os, subprocess, tempfile
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
CAPTURES = os.path.join(ROOT, 'captures')
OUT = os.path.join(ROOT, 'docs', 'media')
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'


def font(size):
    try:
        return ImageFont.truetype(FONT, size)
    except OSError:
        return ImageFont.load_default()


def load(ref):
    return Image.open(os.path.join(CAPTURES, ref + '.png')).convert('RGB')


def label(im, text, corner='tl', size=None):
    """A caption in a dark box in a corner of the image"""
    size = size or max(14, im.width // 45)
    d = ImageDraw.Draw(im, 'RGBA')
    f = font(size)
    x0, y0, x1, y1 = d.textbbox((0, 0), text, font=f)
    w, h, pad, m = x1 - x0, y1 - y0, size // 2, size // 2
    x = m if corner[1] == 'l' else im.width - w - 2 * pad - m
    y = m if corner[0] == 't' else im.height - h - 2 * pad - m
    d.rectangle((x, y, x + w + 2 * pad, y + h + 2 * pad), fill=(0, 0, 0, 170))
    d.text((x + pad - x0, y + pad - y0), text, font=f, fill=(255, 238, 136))
    return im


def save(im, name, width=None, quality=86):
    if width and im.width != width:
        im = im.resize((width, round(im.height * width / im.width)), Image.LANCZOS)
    p = os.path.join(OUT, name)
    im.save(p, quality=quality, optimize=True, progressive=True)
    print(f'{name}: {im.width}x{im.height}, {os.path.getsize(p) // 1024} KB')


def split(a, b, la, lb, box=None):
    """Left half of a, right half of b (the same camera), a white line between them"""
    if box:
        a, b = a.crop(box), b.crop(box)
    im = a.copy()
    w = im.width // 2
    im.paste(b.crop((w, 0, b.width, b.height)), (w, 0))
    ImageDraw.Draw(im).rectangle((w - 2, 0, w + 1, im.height), fill=(255, 255, 255))
    return label(label(im, la, 'tl'), lb, 'tr')


def row(images, labels, gap=6):
    w, h = images[0].size
    im = Image.new('RGB', (len(images) * w + (len(images) - 1) * gap, h), (20, 20, 20))
    for i, (x, t) in enumerate(zip(images, labels)):
        im.paste(label(x.copy(), t, 'tl', size=max(14, w // 28)), (i * (w + gap), 0))
    return im


def grid(cells, cols, cw=640, ch=360, gap=4):
    rows = (len(cells) + cols - 1) // cols
    im = Image.new('RGB', (cols * cw + (cols - 1) * gap, rows * ch + (rows - 1) * gap), (20, 20, 20))
    for i, (ref, t) in enumerate(cells):
        x = label(load(ref).resize((cw, ch), Image.LANCZOS), t, 'tl', size=18)
        im.paste(x, ((i % cols) * (cw + gap), (i // cols) * (ch + gap)))
    return im


def ffmpeg(*args):
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', *args], check=True)


def webp(src, name, width, fps, quality, boomerang=False, start=0.0, duration=None, crop=None):
    """An animated WebP from a capture's video (looping); boomerang: forwards then backwards, a seamless loop"""
    trim = (['-ss', str(start)] if start else []) + (['-t', str(duration)] if duration else [])
    scale = (f'crop={crop},' if crop else '') + f'fps={fps},scale={width}:-2:flags=lanczos'
    vf = f'{scale},split[f][r];[r]reverse[rr];[f][rr]concat=n=2:v=1' if boomerang else scale
    dst = os.path.join(OUT, name)
    # Pillow, not ffmpeg's libwebp_anim: every frame a keyframe (kmin = kmax = 1). Partial frame updates leave
    # blocky squares in smooth gradients like the sunset sky, for about the same size
    with tempfile.TemporaryDirectory() as tmp:
        ffmpeg(*trim, '-i', src, '-vf', vf, os.path.join(tmp, '%04d.png'))
        frames = [Image.open(os.path.join(tmp, f)).convert('RGB') for f in sorted(os.listdir(tmp))]
    frames[0].save(dst, save_all=True, append_images=frames[1:], duration=round(1000 / fps), loop=0,
                   quality=quality, method=6, kmin=1, kmax=1, minimize_size=False, allow_mixed=False)
    print(f'{name}: {os.path.getsize(dst) // 1024} KB')


def reel(capture, paths, dst, fade=0.8):
    """The paths joined with cross-fades"""
    srcs = [os.path.join(CAPTURES, capture, p + '.mp4') for p in paths]
    durs = [float(subprocess.run(['ffprobe', '-v', 'error', '-show_entries', 'format=duration', '-of', 'csv=p=0', s],
                                 capture_output=True, text=True, check=True).stdout) for s in srcs]
    inputs = sum((['-i', s] for s in srcs), [])
    chain, prev, offset = [], '0:v', 0.0
    for i in range(1, len(srcs)):
        offset += durs[i - 1] - fade
        out = f'v{i}'
        chain.append(f'[{prev}][{i}:v]xfade=transition=fade:duration={fade}:offset={offset:.3f}[{out}]')
        prev = out
    ffmpeg(*inputs, '-filter_complex', ';'.join(chain), '-map', f'[{prev}]', '-c:v', 'libx264', '-crf', '18',
           '-preset', 'slow', '-pix_fmt', 'yuv420p', dst)
    print(f'{os.path.relpath(dst, ROOT)}: {sum(durs) - fade * (len(srcs) - 1):.1f} s')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--capture', required=True, help='the capture label (captures/<label>), with every shot and path')
    p.add_argument('--baseline', default='00-baseline', help='the first version, for the before/after')
    p.add_argument('--no-video', action='store_true')
    a = p.parse_args()
    C, B = a.capture, a.baseline
    os.makedirs(OUT, exist_ok=True)

    # Before / after
    save(split(load(f'{B}/03_village_night'), load(f'{C}/03_village_night'), 'First version', 'Today'),
         'hdr-before-after.jpg', 1600)
    save(split(load(f'{C}/26_knight_day__ibl0'), load(f'{C}/26_knight_day'), 'Constant ambient', 'Image-based lighting'),
         'ibl-before-after.jpg', 1600)
    box = (500, 60, 1500, 620)
    save(row([load(f'{C}/24_smithy_day{s}').crop(box) for s in ('__ibl0', '__ibl1', '')],
             ['Constant ambient', '+ SH9 diffuse', '+ specular (split sum)']), 'ibl-steps.jpg', 1800)
    box = (560, 150, 1440, 810)
    save(row([load(f'{C}/30_mirror_shield_sunset__noprobes').crop(box), load(f'{C}/30_mirror_shield_sunset').crop(box)],
             ['Sky only', 'Reflection probe']), 'probes-shield.jpg', 1400)
    box = (100, 90, 1820, 690)
    a_, b_ = load(f'{C}/20_material_grid_day__furnace_noms').crop(box), load(f'{C}/20_material_grid_day__furnace').crop(box)
    im = Image.new('RGB', (a_.width, 2 * a_.height + 6), (20, 20, 20))
    im.paste(label(a_, 'Single scattering', 'tl', 30), (0, 0))
    im.paste(label(b_, 'With multiple-scattering compensation', 'tl', 30), (0, a_.height + 6))
    save(im, 'furnace.jpg', 1200)

    # Grids
    ops = [('', 'AgX Punchy (default)'), ('__op_agx_base', 'AgX'), ('__op_pbr_neutral', 'Khronos PBR Neutral'),
           ('__op_aces_hill', 'ACES (Hill)'), ('__op_aces_narkowicz', 'ACES (Narkowicz)'), ('__op_hable', 'Hable'),
           ('__op_reinhard', 'Reinhard'), ('__op_reinhard_ext', 'Reinhard extended'), ('__clamp', 'Clipped at white')]
    save(grid([(f'{C}/13_statue_night{s}', t) for s, t in ops], 3), 'tonemap-operators.jpg', 1600)
    save(grid([(f'{C}/20_material_grid_day__roughness', 'Roughness'),
               (f'{C}/10_bonfire_villagers_night__mirror', 'Every surface a mirror: the probes'),
               (f'{C}/26_knight_day__skylight', 'Sky light only'),
               (f'{C}/13_statue_night__glow', 'Bloom only')], 2), 'debug-views.jpg', 1280)

    # Gallery and single images
    for shot, name in [('03_village_night', 'gallery-village-night'), ('17_shore_glitter_sunset', 'gallery-shore-sunset'),
                       ('13_statue_night', 'gallery-statue-night'), ('18_moon_stars', 'gallery-moon'),
                       ('01_village_overview_day', 'gallery-overview-day'), ('10_bonfire_villagers_night', 'particles-bonfire')]:
        save(load(f'{C}/{shot}'), name + '.jpg', 1280, 84)
    save(load(f'{C}/10_bonfire_villagers_night').crop((350, 60, 1260, 620)), 'character-villagers.jpg', 910)

    if a.no_video:
        return
    # Animations and videos
    cap = lambda p: os.path.join(CAPTURES, C, p + '.mp4')
    webp(cap('flight_village_sunset'), 'hero.webp', 880, 12, 72)
    webp(cap('orbit_bell_day'), 'probes-bell-orbit.webp', 480, 12, 60, boomerang=True, crop='1080:1080:420:0')
    reel(C, ['flight_village_sunset', 'pan_glitter_sunset', 'orbit_bell_day', 'flight_night_descent'],
         os.path.join(CAPTURES, C, 'reel.mp4'))
    teaser = os.path.join(CAPTURES, 'readme-media', 'teaser.mp4')
    os.makedirs(os.path.dirname(teaser), exist_ok=True)
    ffmpeg('-i', os.path.join(CAPTURES, C, 'reel.mp4'), '-t', '25', '-vf', 'scale=1280:-2:flags=lanczos', '-c:v', 'libx264',
           '-crf', '27', '-preset', 'slow', '-pix_fmt', 'yuv420p', '-movflags', '+faststart', '-an', teaser)
    print(f'{os.path.relpath(teaser, ROOT)}: {os.path.getsize(teaser) // 1024} KB (GitHub accepts up to 10 MB)')


if __name__ == '__main__':
    main()
