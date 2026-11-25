#!/usr/bin/env python3
"""Captures of the demo for the step-by-step comparisons of the rendering features (see README.md here).

  capture.py run [--label NAME] [--shots FILE] [--size 1920x1080] [--only REGEX] [--no-video]
      runs the game in capture mode (CG_CAPTURE) on the shot list; images, path frames, videos and metrics go to
      captures/<label>/ (label: the given name, else the git commit, with "-dirty" for local changes)
  capture.py compare A B [--out DIR]
      side-by-side images of two captures, an HTML page with a slider per shot, and a table of the timings
  capture.py progression LABEL1 LABEL2 ... [--out DIR]
      for each shot, one strip with the versions in order (the step-by-step improvement), plus an HTML page
  capture.py video LABEL [--gif WIDTH]
      (again) makes the videos (MP4, optionally a GIF) of the paths of a capture run with --keep-frames
"""
import argparse, datetime, html, json, os, re, shutil, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
CAPTURES = os.path.join(ROOT, 'captures')
DEFAULT_SHOTS = os.path.join(ROOT, 'tools', 'capture', 'shots.json')


def git(*args):
    return subprocess.run(['git', *args], cwd=ROOT, capture_output=True, text=True).stdout.strip()


def default_label():
    label = git('describe', '--always', '--tags')
    if git('status', '--porcelain', '--untracked-files=no'):
        label += '-dirty'
    return label


def load_metrics(label):
    p = os.path.join(CAPTURES, label, 'metrics.json')
    return json.load(open(p)) if os.path.exists(p) else {}


def shot_images(label):
    d = os.path.join(CAPTURES, label)
    return sorted(f[:-4] for f in os.listdir(d) if f.endswith('.png'))


# ------------------------------------------------------------------------------------------------------------- run
def cmd_run(a):
    label = a.label or default_label()
    out = os.path.join(CAPTURES, label)
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(out)
    shots = json.load(open(a.shots))
    if a.only:
        rx = re.compile(a.only)
        shots['shots'] = [s for s in shots.get('shots', []) if rx.search(s['name'])]
        shots['paths'] = [p for p in shots.get('paths', []) if rx.search(p['name'])]
    used = os.path.join(out, 'shots.json')
    json.dump(shots, open(used, 'w'), indent=1)
    exe = os.path.join(ROOT, a.build, 'CGProject')
    # the paths' frames (uncompressed, ~6 MB each) go to a local temporary directory: writing them through the
    # Windows mount of WSL takes about a second per frame
    frames = tempfile.mkdtemp(prefix='cg_capture_')
    env = dict(os.environ, CG_CAPTURE=used, CG_CAPTURE_OUT=out, CG_CAPTURE_FRAMES=frames, CG_WINDOW=a.size)
    print(f'capture {label}: {len(shots.get("shots", []))} shots, {len(shots.get("paths", []))} paths -> {out}')
    t0 = datetime.datetime.now()
    r = subprocess.run([exe], cwd=os.path.join(ROOT, a.build), env=env, capture_output=True, text=True,
                       timeout=a.timeout)
    open(os.path.join(out, 'log.txt'), 'w').write(r.stdout + r.stderr)
    if 'CG_CAPTURE: done' not in r.stdout:
        sys.exit(f'the capture did not finish (exit {r.returncode}), see {out}/log.txt')
    info = {'label': label, 'commit': git('rev-parse', 'HEAD'), 'describe': git('describe', '--always', '--tags'),
            'dirty': bool(git('status', '--porcelain', '--untracked-files=no')), 'date': t0.isoformat(timespec='seconds'),
            'seconds': round((datetime.datetime.now() - t0).total_seconds(), 1), 'size': a.size}
    json.dump(info, open(os.path.join(out, 'info.json'), 'w'), indent=1)
    if not a.no_video:
        make_videos(label, frames, a.gif)
    if a.keep_frames or a.no_video:
        for p in shots.get('paths', []):
            if os.path.isdir(os.path.join(frames, p['name'])):
                shutil.move(os.path.join(frames, p['name']), os.path.join(out, p['name']))
    shutil.rmtree(frames, ignore_errors=True)
    print(f'done in {info["seconds"]} s')


def make_videos(label, frames_root=None, gif_width=0):
    d = os.path.join(CAPTURES, label)
    if not shutil.which('ffmpeg'):
        print('ffmpeg not found: the path frames stay as images')
        return
    shots = json.load(open(os.path.join(d, 'shots.json')))
    for p in shots.get('paths', []):
        frames = os.path.join(frames_root or d, p['name'])
        if not os.path.isdir(frames):
            continue
        fps = str(p.get('fps', 30))
        mp4 = os.path.join(d, p['name'] + '.mp4')
        gif = os.path.join(d, p['name'] + '.gif')
        subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-framerate', fps, '-i', os.path.join(frames, '%05d.tga'),
                        '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-crf', '18', mp4], check=True)
        made = [mp4]
        if gif_width:
            # GIF (for the README): small, 12 fps, its own palette
            subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', mp4, '-vf',
                            f'fps=12,scale={gif_width}:-1:flags=lanczos,split[a][b];[a]palettegen[p];[b][p]paletteuse',
                            gif], check=True)
            made.append(gif)
        print(f'  {p["name"]}: ' + ', '.join(os.path.relpath(f, ROOT) for f in made))


# -------------------------------------------------------------------------------------------------------- compare
VISIBLE = 8         # a channel difference above this (out of 255) counts as a visible change


def image_diff(ia, ib):
    """How much two RGB images differ: pixels changed (any channel), pixels changed visibly (> VISIBLE),
    mean absolute error, RMSE (0-255) and PSNR (dB) over all channels, largest channel difference"""
    import math
    from PIL import ImageChops, ImageStat
    d = ImageChops.difference(ia, ib)
    n = ia.width * ia.height
    m = d.split()
    mx = ImageChops.lighter(ImageChops.lighter(m[0], m[1]), m[2])      # largest channel difference per pixel
    h = mx.histogram()
    changed = n - h[0]
    visible = sum(h[VISIBLE + 1:])
    st = ImageStat.Stat(d)
    mae = sum(st.mean) / 3
    rmse = math.sqrt(sum(r * r for r in st.rms) / 3)
    psnr = float('inf') if rmse == 0 else 20 * math.log10(255.0 / rmse)
    return {'changed': changed, 'changed_pct': 100.0 * changed / n, 'visible': visible,
            'visible_pct': 100.0 * visible / n, 'mae': mae, 'rmse': rmse, 'psnr': psnr,
            'max': max(i for i, c in enumerate(h) if c)}


def clipped_pct(img):
    """Percentage of the pixels with at least one channel at 255: highlights clipped by the display mapping
    (a clamped image piles up there; a tone-mapped one should have almost none)"""
    from PIL import ImageChops
    r, g, b = (c.point(lambda v: 255 if v == 255 else 0) for c in img.split())
    return 100.0 * ImageChops.lighter(ImageChops.lighter(r, g), b).histogram()[255] / (img.width * img.height)


def diff_text(df):
    psnr = 'inf' if df['psnr'] == float('inf') else f"{df['psnr']:.1f} dB"
    return (f"{df['changed']:,} pixels changed ({df['changed_pct']:.2f}%), {df['visible']:,} visibly "
            f"(> {VISIBLE}/255: {df['visible_pct']:.2f}%); RMSE {df['rmse']:.2f}/255, PSNR {psnr}, "
            f"mean abs. {df['mae']:.2f}, max {df['max']}")


def timing_cell(m):
    if not m:
        return '-'
    return f'{m["frame_ms"]:.2f} ms (GPU {m["gpu_total_ms"]:.2f})'


def cmd_compare(a):
    from PIL import Image, ImageDraw
    out = a.out or os.path.join(CAPTURES, f'compare_{a.A}_vs_{a.B}')
    os.makedirs(out, exist_ok=True)
    ma, mb = load_metrics(a.A), load_metrics(a.B)
    names = [n for n in shot_images(a.A) if n in shot_images(a.B)]
    rows = []
    diffs = {}
    for n in names:
        ia = Image.open(os.path.join(CAPTURES, a.A, n + '.png')).convert('RGB')
        ib = Image.open(os.path.join(CAPTURES, a.B, n + '.png')).convert('RGB').resize(ia.size)
        diffs[n] = image_diff(ia, ib)
        diffs[n]['clipped'] = (clipped_pct(ia), clipped_pct(ib))
        w, h = ia.size
        sbs = Image.new('RGB', (w * 2 + 8, h + 40), (20, 20, 20))
        sbs.paste(ia, (0, 40)); sbs.paste(ib, (w + 8, 40))
        dr = ImageDraw.Draw(sbs)
        dr.text((10, 12), f'{a.A}   {timing_cell(ma.get(n))}', fill=(230, 230, 230))
        dr.text((w + 18, 12), f'{a.B}   {timing_cell(mb.get(n))}', fill=(230, 230, 230))
        sbs.save(os.path.join(out, n + '.jpg'), quality=92)
        rows.append(n)
    # slider page: the images are referenced, not copied
    rel = lambda label, n: os.path.relpath(os.path.join(CAPTURES, label, n + '.png'), out)
    body = []
    for n in rows:
        body.append(f'''<h2>{html.escape(n)}</h2><p>{html.escape(a.A)}: {timing_cell(ma.get(n))} &nbsp;|&nbsp;
{html.escape(a.B)}: {timing_cell(mb.get(n))}<br><span class="diff">Difference: {diff_text(diffs[n])}; clipped pixels
{diffs[n]['clipped'][0]:.2f}% / {diffs[n]['clipped'][1]:.2f}%</span></p>
<div class="frame"><img src="{rel(a.B, n)}"><img class="top" src="{rel(a.A, n)}"><div class="line"></div></div>
<input type="range" min="0" max="100" value="50" step="0.1" oninput="slide(this)">''')
    # both images exactly the same size, one over the other: the left one is revealed by a clip up to the slider
    page = f'''<!doctype html><meta charset="utf-8"><title>{html.escape(a.A)} vs {html.escape(a.B)}</title>
<style>body{{background:#111;color:#ddd;font-family:sans-serif;margin:24px}}
.frame{{position:relative;max-width:1400px;line-height:0}} .frame img{{width:100%;display:block}}
.frame .top{{position:absolute;top:0;left:0;clip-path:inset(0 50% 0 0)}}
.diff{{color:#9cf}} .line{{position:absolute;top:0;bottom:0;left:50%;width:2px;margin-left:-1px;background:#fff}}
input{{width:100%;max-width:1400px;display:block;margin:6px 0 28px}}</style>
<script>function slide(r){{const f=r.previousElementSibling, v=r.value;
f.querySelector('.top').style.clipPath='inset(0 '+(100-v)+'% 0 0)'; f.querySelector('.line').style.left=v+'%';}}</script>
<h1>{html.escape(a.A)} (left) vs {html.escape(a.B)} (right)</h1>{''.join(body)}'''
    open(os.path.join(out, 'index.html'), 'w').write(page)
    with open(os.path.join(out, 'timings.md'), 'w') as f:
        f.write(f'| Shot | {a.A} frame ms | {a.B} frame ms | {a.A} GPU ms | {a.B} GPU ms | pixels changed | '
                f'visibly (> {VISIBLE}) | RMSE | PSNR | {a.A} clipped | {a.B} clipped |\n'
                f'|---|---|---|---|---|---|---|---|---|---|---|\n')
        for n in rows:
            x, y, df = ma.get(n, {}), mb.get(n, {}), diffs[n]
            psnr = 'inf' if df['psnr'] == float('inf') else f"{df['psnr']:.1f} dB"
            f.write(f'| {n} | {x.get("frame_ms", 0):.2f} | {y.get("frame_ms", 0):.2f} | {x.get("gpu_total_ms", 0):.2f} | '
                    f'{y.get("gpu_total_ms", 0):.2f} | {df["changed_pct"]:.2f}% | {df["visible_pct"]:.2f}% | '
                    f'{df["rmse"]:.2f} | {psnr} | {df["clipped"][0]:.2f}% | {df["clipped"][1]:.2f}% |\n')
    print(f'{len(rows)} shots -> {os.path.relpath(out, ROOT)} (index.html, timings.md, side-by-side .jpg)')


def cmd_progression(a):
    from PIL import Image, ImageDraw
    out = a.out or os.path.join(CAPTURES, 'progression')
    os.makedirs(out, exist_ok=True)
    common = set(shot_images(a.labels[0]))
    for l in a.labels[1:]:
        common &= set(shot_images(l))
    metrics = [load_metrics(l) for l in a.labels]
    for n in sorted(common):
        ims = [Image.open(os.path.join(CAPTURES, l, n + '.png')).convert('RGB') for l in a.labels]
        w = 640
        ims = [im.resize((w, int(im.height * w / im.width))) for im in ims]
        h = ims[0].height
        strip = Image.new('RGB', (len(ims) * (w + 6), h + 34), (20, 20, 20))
        dr = ImageDraw.Draw(strip)
        for i, (im, l, m) in enumerate(zip(ims, a.labels, metrics)):
            strip.paste(im, (i * (w + 6), 34))
            dr.text((i * (w + 6) + 8, 10), f'{i + 1}. {l}   {timing_cell(m.get(n))}', fill=(230, 230, 230))
        strip.save(os.path.join(out, n + '.jpg'), quality=90)
    print(f'{len(common)} shots x {len(a.labels)} versions -> {os.path.relpath(out, ROOT)}')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('run')
    r.add_argument('--label'); r.add_argument('--shots', default=DEFAULT_SHOTS)
    r.add_argument('--size', default='1920x1080'); r.add_argument('--only')
    r.add_argument('--build', default='build'); r.add_argument('--timeout', type=int, default=3600)
    r.add_argument('--no-video', action='store_true', help='do not make the videos (the path frames are kept in the capture)')
    r.add_argument('--gif', type=int, default=0, metavar='WIDTH', help='also make GIFs of the paths, this wide (e.g. 640)')
    r.add_argument('--keep-frames', action='store_true', help='keep the path frames in the capture after making the videos')
    c = sub.add_parser('compare'); c.add_argument('A'); c.add_argument('B'); c.add_argument('--out')
    g = sub.add_parser('progression'); g.add_argument('labels', nargs='+'); g.add_argument('--out')
    v = sub.add_parser('video'); v.add_argument('label'); v.add_argument('--gif', type=int, default=0, metavar='WIDTH')
    a = p.parse_args()
    {'run': cmd_run, 'compare': cmd_compare, 'progression': cmd_progression,
     'video': lambda a: make_videos(a.label, None, a.gif)}[a.cmd](a)


if __name__ == '__main__':
    main()
