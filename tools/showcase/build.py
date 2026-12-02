#!/usr/bin/env python3
"""Builds the showcase site (static pages, published with GitHub Pages) from the captures: one page per chapter, as
described by a spec (tools/showcase/showcase.json: HDR, in showcase/hdr; ibl-pbr.json: IBL and PBR, in
showcase/ibl-pbr), for every feature a short text and one or two comparisons; and the landing page showcase/index.html
(--landing tools/showcase/site.json), which links the chapters and plays the reel.

  python3 tools/showcase/build.py [--spec FILE] [--out DIR] [--html-only]
  python3 tools/showcase/build.py --landing tools/showcase/site.json

--html-only rewrites the page's index.html and leaves its media as they are (no new image or video files: the site is
in git, and re-encoded media would be new files to store).

The captures come from tools/capture/capture.py (history: every version; the current one carries the in-build
variants). Item kinds of the spec:
  compare  two images "label/shot" (a = before, b = after) as a slider; "crop": a region [x, y, w, h] of the 1920x1080
           image, or "auto" (the w x h window, "cropSize" (default 480x270), where the two differ most), enlarged
           "zoom" times (nearest: the pixels stay visible); "stretch": the contrast of the crop multiplied around its
           mean (for differences of one 8-bit step, as dithering); "full": false shows only the crop; "diff": k also
           shows |a - b| times k (of the crop, if any): where the two differ
  image    one image "label/shot" with its caption (e.g. a debug view)
  grid     several images, each with its caption, side by side (e.g. the tone mapping operators)
  strip    one shot in several versions, in order (the progression)
  video    two videos "label/path" side by side, played together (re-encoded for the web: "crf", default 26)
  clip     one video "label/path" ("src"), looping, with its caption
A spec's "home" (optional) is the link back to the landing page.
"""
import argparse, html, json, os, shutil, subprocess, sys
from PIL import Image, ImageChops, ImageDraw

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
CAPTURES = os.path.join(ROOT, 'captures')


def capture_file(ref, ext):
    p = os.path.join(CAPTURES, ref + ext)
    if not os.path.exists(p):
        sys.exit(f'missing capture: captures/{ref}{ext} (run tools/capture/capture.py history)')
    return p


def load(ref):
    return Image.open(capture_file(ref, '.png')).convert('RGB')


def auto_crop(a, b, w, h):
    """The w x h window where a and b differ most (summed absolute difference, on an 8x smaller grid)"""
    k = 8
    d = ImageChops.difference(a, b).convert('L').resize((a.width // k, a.height // k), Image.BOX)
    W, H, ww, hh = d.width, d.height, max(1, w // k), max(1, h // k)
    px = d.load()
    integral = [[0] * (W + 1) for _ in range(H + 1)]
    for y in range(H):
        row = 0
        for x in range(W):
            row += px[x, y]
            integral[y + 1][x + 1] = integral[y][x + 1] + row
    best, bx, by = -1, 0, 0
    for y in range(H - hh + 1):
        for x in range(W - ww + 1):
            s = integral[y + hh][x + ww] - integral[y][x + ww] - integral[y + hh][x] + integral[y][x]
            if s > best:
                best, bx, by = s, x, y
    return [bx * k, by * k, w, h]


def stretch(im, mean, k):
    return Image.merge('RGB', [c.point(lambda v, m=m: max(0, min(255, round((v - m) * k + 128))))
                               for c, m in zip(im.split(), mean)])


def label_image(im, text):
    im = im.copy()
    d = ImageDraw.Draw(im)
    w = 8 + 7 * len(text)
    d.rectangle((0, 0, w, 24), fill=(0, 0, 0))
    d.text((6, 6), text, fill=(255, 230, 120))
    return im


class Builder:
    def __init__(self, out, write=True):
        self.out = out
        self.media = os.path.join(out, 'media')
        self.write = write

    def encode(self, src, dst, crf):
        """A capture's video re-encoded for the web: the captures' videos are near lossless (CRF 18), ~5 MB a second"""
        os.makedirs(os.path.join(self.out, os.path.dirname(dst)), exist_ok=True)
        if self.write:
            subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', src, '-c:v', 'libx264', '-crf', str(crf),
                            '-preset', 'slow', '-pix_fmt', 'yuv420p', '-movflags', '+faststart',
                            os.path.join(self.out, dst)], check=True)

    def save(self, im, name, lossless=False):
        """Saved under media/; returns the path relative to index.html. Crops (and anything compared at the level of
        single 8-bit steps) are PNG: a JPEG's own artifacts would hide what they show"""
        name += '.png' if lossless else '.jpg'
        p = os.path.join(self.media, name)
        if not self.write:
            return 'media/' + name
        os.makedirs(os.path.dirname(p), exist_ok=True)
        im.save(p, optimize=True) if lossless else im.save(p, quality=90, optimize=True)
        return 'media/' + name

    def compare(self, fid, n, it):
        a, b = load(it['a']), load(it['b'])
        views = []
        if it.get('full', True):
            views.append({'a': self.save(a, f'{fid}/{n}_a'), 'b': self.save(b, f'{fid}/{n}_b'), 'kind': 'full'})
        crop = it.get('crop')
        box = None
        if crop:
            cw, ch = it.get('cropSize', [480, 270])
            x, y, w, h = auto_crop(a, b, cw, ch) if crop == 'auto' else crop
            box = (x, y, x + w, y + h)
            ca, cb = a.crop(box), b.crop(box)
            note = f'crop {w}x{h} at ({x}, {y})'
            if it.get('stretch'):
                from PIL import ImageStat
                mean = ImageStat.Stat(ca).mean
                ca, cb = stretch(ca, mean, it['stretch']), stretch(cb, mean, it['stretch'])
                note += f', contrast x{it["stretch"]}'
            z = it.get('zoom', 2)
            if z != 1:
                ca, cb = ca.resize((w * z, h * z), Image.NEAREST), cb.resize((w * z, h * z), Image.NEAREST)
                note += f', enlarged x{z}'
            views.append({'a': self.save(ca, f'{fid}/{n}_crop_a', True), 'b': self.save(cb, f'{fid}/{n}_crop_b', True),
                          'kind': note})
        diff = None
        if it.get('diff'):
            k = it['diff']
            da, db = (a.crop(box), b.crop(box)) if box else (a, b)
            d = ImageChops.difference(da, db).point(lambda v: min(255, v * k))
            if box and it.get('zoom', 2) != 1:
                d = d.resize((d.width * it.get('zoom', 2), d.height * it.get('zoom', 2)), Image.NEAREST)
            diff = {'src': self.save(d, f'{fid}/{n}_diff', True), 'note': f'|difference| x{k}'}
        return {'kind': 'compare', 'views': views, 'aLabel': it.get('aLabel', it['a']), 'bLabel': it.get('bLabel', it['b']),
                'caption': it.get('caption', ''), 'diff': diff}

    def image(self, fid, n, it):
        return {'kind': 'image', 'src': self.save(load(it['ref']), f'{fid}/{n}_image'), 'caption': it.get('caption', '')}

    def grid(self, fid, n, it, refs=None):
        cells = it['images'] if refs is None else refs
        cols = it.get('columns', 3)
        cw, ch = 640, 360
        rows = (len(cells) + cols - 1) // cols
        sheet = Image.new('RGB', (cols * cw + (cols - 1) * 4, rows * ch + (rows - 1) * 4), (24, 24, 24))
        for i, c in enumerate(cells):
            im = label_image(load(c['ref']).resize((cw, ch), Image.LANCZOS), c['caption'])
            sheet.paste(im, ((i % cols) * (cw + 4), (i // cols) * (ch + 4)))
        return {'kind': 'image', 'src': self.save(sheet, f'{fid}/{n}_grid'), 'caption': it.get('caption', '')}

    def strip(self, fid, n, it):
        refs = [{'ref': f'{l}/{it["shot"]}', 'caption': f'{i + 1}. {l}'} for i, l in enumerate(it['labels'])]
        return self.grid(fid, n, dict(it, columns=it.get('columns', 3)), refs)

    def video(self, fid, n, it):
        srcs = []
        for k in ('a', 'b'):
            dst = f'media/{fid}/{n}_{k}.mp4'
            self.encode(capture_file(it[k], '.mp4'), dst, it.get('crf', 26))
            srcs.append(dst)
        return {'kind': 'video', 'a': srcs[0], 'b': srcs[1], 'aLabel': it.get('aLabel', it['a']),
                'bLabel': it.get('bLabel', it['b']), 'caption': it.get('caption', '')}

    def clip(self, fid, n, it):
        dst = f'media/{fid}/{n}_clip.mp4'
        self.encode(capture_file(it['src'], '.mp4'), dst, it.get('crf', 26))
        return {'kind': 'clip', 'src': dst, 'caption': it.get('caption', '')}


PAGE_CSS = """
body { background: #141414; color: #ddd; font: 15px/1.5 system-ui, sans-serif; margin: 0; }
main { max-width: 1240px; margin: 0 auto; padding: 24px; }
h1 { font-weight: 600; } h2 { margin-top: 56px; border-bottom: 1px solid #333; padding-bottom: 6px; }
nav a { color: #9cf; margin-right: 14px; white-space: nowrap; } a { color: #9cf; }
.text { max-width: 900px; color: #ccc; } .caption { color: #aaa; margin: 6px 0 22px; }
.cmp { position: relative; width: 100%; user-select: none; line-height: 0; }
.cmp img { width: 100%; display: block; image-rendering: pixelated; }
.cmp .top { position: absolute; top: 0; left: 0; height: 100%; overflow: hidden; }
.cmp .top img { width: auto; height: 100%; max-width: none; }
.cmp input { position: absolute; left: 0; bottom: 8px; width: 100%; }
.tag { position: absolute; top: 8px; padding: 2px 8px; background: #000a; color: #fe8; font-size: 13px; line-height: 1.6; }
.tag.l { left: 8px; } .tag.r { right: 8px; }
.view { margin-top: 10px; color: #888; font-size: 13px; }
.videos { display: flex; gap: 8px; } .videos figure { margin: 0; flex: 1; } .videos video { width: 100%; }
figcaption { color: #fe8; font-size: 13px; } button { margin: 6px 0; }
img.full { width: 100%; } video.full { width: 100%; display: block; }
.home { display: inline-block; margin-bottom: 8px; }
.chapters { display: grid; grid-template-columns: repeat(auto-fill, minmax(340px, 1fr)); gap: 20px; margin-top: 24px; }
.chapter { background: #1d1d1d; border: 1px solid #333; text-decoration: none; color: #ddd; display: block; }
.chapter:hover { border-color: #9cf; } .chapter img { width: 100%; display: block; }
.chapter div { padding: 10px 14px 14px; } .chapter b { color: #9cf; font-size: 17px; }
"""

PAGE_JS = """
for (const c of document.querySelectorAll('.cmp')) {
  const top = c.querySelector('.top'), img = top.querySelector('img'), r = c.querySelector('input');
  const set = () => { top.style.width = r.value + '%'; img.style.width = c.clientWidth + 'px'; };
  r.addEventListener('input', set); window.addEventListener('resize', set); set();
}
for (const v of document.querySelectorAll('.videos')) {
  const [a, b] = v.querySelectorAll('video');
  v.parentElement.querySelector('button').onclick = () => { a.currentTime = b.currentTime = 0; a.play(); b.play(); };
}
"""


def render_item(r):
    e = html.escape
    if r['kind'] == 'compare':
        out = []
        for v in r['views']:
            out.append(f'<div class="view">{e(v["kind"])}: drag the slider ({e(r["aLabel"])} left, {e(r["bLabel"])} right)</div>'
                       f'<div class="cmp"><img src="{v["b"]}" alt=""><div class="top"><img src="{v["a"]}" alt=""></div>'
                       f'<span class="tag l">{e(r["aLabel"])}</span><span class="tag r">{e(r["bLabel"])}</span>'
                       f'<input type="range" min="0" max="100" value="50"></div>')
        if r.get('diff'):
            out.append(f'<div class="view">{e(r["diff"]["note"])}: where the two differ</div><img class="full" src="{r["diff"]["src"]}" alt="">')
        return ''.join(out) + f'<p class="caption">{e(r["caption"])}</p>'
    if r['kind'] == 'image':
        return f'<img class="full" src="{r["src"]}" alt=""><p class="caption">{e(r["caption"])}</p>'
    if r['kind'] == 'clip':
        return (f'<video class="full" src="{r["src"]}" controls muted loop playsinline preload="metadata"></video>'
                f'<p class="caption">{html.escape(r["caption"])}</p>')
    if r['kind'] == 'video':
        return (f'<div><button>play both from the start</button><div class="videos">'
                f'<figure><video src="{r["a"]}" controls muted loop preload="metadata"></video><figcaption>{e(r["aLabel"])}</figcaption></figure>'
                f'<figure><video src="{r["b"]}" controls muted loop preload="metadata"></video><figcaption>{e(r["bLabel"])}</figcaption></figure>'
                f'</div></div><p class="caption">{e(r["caption"])}</p>')
    raise ValueError(r['kind'])


def page(title, body):
    e = html.escape
    return (f'<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><title>{e(title)}</title>'
            f'<meta name="viewport" content="width=device-width, initial-scale=1"><style>{PAGE_CSS}</style></head>'
            f'<body><main>{body}</main><script>{PAGE_JS}</script></body></html>\n')


def landing(spec_file, out, write):
    """The landing page: the title, the reel, a card per chapter (its thumbnail from a capture)"""
    spec = json.load(open(spec_file))
    e = html.escape
    b = Builder(out, write)
    if write and os.path.isdir(b.media):
        shutil.rmtree(b.media)
    body = f'<h1>{e(spec["title"])}</h1><p class="text">{spec["intro"]}</p>'   # (the intro may hold links)
    if spec.get('reel'):
        body += render_item(b.clip('reel', 0, spec['reel']))
    cards = []
    for n, c in enumerate(spec['chapters']):
        thumb = b.save(load(c['thumb']).resize((640, 360), Image.LANCZOS), f'chapters/{n}')
        cards.append(f'<a class="chapter" href="{e(c["href"])}"><img src="{thumb}" alt=""><div><b>{e(c["title"])}</b>'
                     f'<p>{e(c["text"])}</p></div></a>')
    body += '<div class="chapters">' + ''.join(cards) + '</div>'
    open(os.path.join(out, 'index.html'), 'w').write(page(spec['title'], body))
    print(f'-> {os.path.relpath(os.path.join(out, "index.html"), ROOT)}')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--spec', default=os.path.join(ROOT, 'tools', 'showcase', 'showcase.json'))
    p.add_argument('--out', default=None, help='default: showcase/hdr for --spec, showcase for --landing')
    p.add_argument('--landing', help='build the landing page from this site spec (tools/showcase/site.json)')
    p.add_argument('--html-only', action='store_true', help='rewrite index.html only, keep the media as they are')
    a = p.parse_args()
    if a.landing:
        return landing(a.landing, a.out or os.path.join(ROOT, 'showcase'), not a.html_only)
    a.out = a.out or os.path.join(ROOT, 'showcase', 'hdr')
    spec = json.load(open(a.spec))
    if not a.html_only and os.path.isdir(os.path.join(a.out, 'media')):
        shutil.rmtree(os.path.join(a.out, 'media'))
    b = Builder(a.out, not a.html_only)
    sections = []
    for f in spec['features']:
        items = [getattr(b, it['kind'])(f['id'], n, it) for n, it in enumerate(f['items'])]
        sections.append((f, items))
        print(f'{f["id"]}: {len(items)} items')
    e = html.escape
    nav = ' '.join(f'<a href="#{f["id"]}">{e(f["title"])}</a>' for f, _ in sections)
    body = ''.join(f'<h2 id="{f["id"]}">{e(f["title"])}</h2><p class="text">{e(f["text"])}</p>'
                   + ''.join(render_item(r) for r in items) for f, items in sections)
    home = f'<a class="home" href="{e(spec["home"])}">← all chapters</a>' if spec.get('home') else ''
    os.makedirs(a.out, exist_ok=True)
    open(os.path.join(a.out, 'index.html'), 'w').write(page(
        spec['title'], f'{home}<h1>{e(spec["title"])}</h1><p class="text">{e(spec["intro"])}</p><nav>{nav}</nav>{body}'))
    print(f'-> {os.path.relpath(os.path.join(a.out, "index.html"), ROOT)}')


if __name__ == '__main__':
    main()
