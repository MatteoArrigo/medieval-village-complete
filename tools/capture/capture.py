#!/usr/bin/env python3
"""Captures of the demo for the step-by-step comparisons of the rendering features (see README.md here).

  capture.py run [--label NAME] [--shots FILE] [--size 1920x1080] [--only REGEX] [--no-video]
      runs the game in capture mode (CG_CAPTURE) on the shot list; images, path frames, videos and metrics go to
      captures/<label>/ (label: the given name, else the git commit, with "-dirty" for local changes)
  capture.py compare A B [--out DIR]
      side-by-side images of two captures, an HTML page with a slider per shot, and a table of the timings
  capture.py progression LABEL1 LABEL2 ... [--out DIR] [--strips]
      an HTML page to explore the versions in order, per shot (the step-by-step improvement): captures/progression/
  capture.py view LABEL [--out DIR]
      the HTML page of one capture (its shots and their variants): captures/<label>/index.html (run makes it too)
  capture.py pages [--labels L1,L2]
      (again) the pages of the existing captures: each capture's own, and the progression of history.json's versions
  capture.py video LABEL [--gif WIDTH]
      (again) makes the videos (MP4, optionally a GIF) of the paths of a capture run with --keep-frames
  capture.py history [--labels L1,L2] [--assets current|commit] [--workdir DIR] [--only REGEX] [--no-video]
      captures every version of history.json (each built from its commit in a git worktree) with the current
      shot list: the whole progression in one command
"""
import argparse, datetime, html, json, os, re, shutil, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
CAPTURES = os.path.join(ROOT, 'captures')
DEFAULT_SHOTS = os.path.join(ROOT, 'tools', 'capture', 'shots.json')
DEFAULT_HISTORY = os.path.join(ROOT, 'tools', 'capture', 'history.json')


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
    shots = json.load(open(a.shots))
    info = {'commit': git('rev-parse', 'HEAD'), 'describe': git('describe', '--always', '--tags'),
            'dirty': bool(git('status', '--porcelain', '--untracked-files=no'))}
    run_capture(a.label or default_label(), shots, os.path.join(ROOT, a.build), a, info)


def run_capture(label, shots, build, a, info):
    """Runs the executable of the build directory in capture mode on a shot list (a dict) into captures/<label>/.
    a: size, only, timeout, no_video, gif, keep_frames; info: what is recorded in info.json about the version"""
    out = os.path.join(CAPTURES, label)
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(out)
    if a.only:
        rx = re.compile(a.only)
        shots['shots'] = [s for s in shots.get('shots', []) if rx.search(s['name'])]
        shots['paths'] = [p for p in shots.get('paths', []) if rx.search(p['name'])]
    used = os.path.join(out, 'shots.json')
    json.dump(shots, open(used, 'w'), indent=1)
    exe = os.path.join(build, 'CGProject')
    # the paths' frames (uncompressed, ~6 MB each) go to a local temporary directory: writing them through the
    # Windows mount of WSL takes about a second per frame
    frames = tempfile.mkdtemp(prefix='cg_capture_')
    env = dict(os.environ, CG_CAPTURE=used, CG_CAPTURE_OUT=out, CG_CAPTURE_FRAMES=frames, CG_WINDOW=a.size)
    print(f'capture {label}: {len(shots.get("shots", []))} shots, {len(shots.get("paths", []))} paths -> {out}')
    t0 = datetime.datetime.now()
    r = subprocess.run([exe], cwd=build, env=env, capture_output=True, text=True, timeout=a.timeout)
    open(os.path.join(out, 'log.txt'), 'w').write(r.stdout + r.stderr)
    if 'CG_CAPTURE: done' not in r.stdout:
        sys.exit(f'the capture did not finish (exit {r.returncode}), see {out}/log.txt')
    info = {'label': label, **info, 'date': t0.isoformat(timespec='seconds'),
            'seconds': round((datetime.datetime.now() - t0).total_seconds(), 1), 'size': a.size}
    json.dump(info, open(os.path.join(out, 'info.json'), 'w'), indent=1)
    if not a.no_video:
        make_videos(label, frames, a.gif)
    if a.keep_frames or a.no_video:
        for p in shots.get('paths', []):
            if os.path.isdir(os.path.join(frames, p['name'])):
                shutil.move(os.path.join(frames, p['name']), os.path.join(out, p['name']))
    shutil.rmtree(frames, ignore_errors=True)
    page = build_explorer([label], out)
    print(f'done in {info["seconds"]} s; explore it: {os.path.relpath(page, ROOT)}')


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


# -------------------------------------------------------------------------------------------------------- history
SUBMODULES = ['external/bullet3', 'external/imgui']
ASSET_DIRS = ['assets/textures', 'assets/models', 'assets/fonts']


def run(cmd, cwd=None, quiet=True):
    r = subprocess.run(cmd, cwd=cwd, capture_output=quiet, text=True)
    if r.returncode != 0:
        sys.exit(f'failed: {" ".join(cmd)}' + (f'\n{r.stdout}{r.stderr}' if quiet else ''))
    return r.stdout.strip() if quiet else ''


def known_settings(commit):
    """The capture settings a version registers (capture.addSetting in its main.cpp)"""
    return set(re.findall(r'addSetting\("(\w+)"', git('show', f'{commit}:src/main.cpp')))


def unsupported(shots, settings):
    """The variants and paths that use settings the version does not have: they are still rendered (so that every
    version runs the same frames, and the animations are at the same point in every shot), then deleted (they
    would be copies of the shot, with a misleading name)"""
    ok = lambda item: set(item.get('settings', {})) <= settings
    names = [f'{shot["name"]}__{v.get("suffix", "variant")}' for shot in shots.get('shots', [])
             for v in shot.get('variants', []) if not ok(v)]
    return names + [p['name'] for p in shots.get('paths', []) if not ok(p)]


def remove_items(label, names):
    out = os.path.join(CAPTURES, label)
    for n in names:
        for f in [n + '.png', n + '.mp4', n + '.gif']:
            if os.path.exists(os.path.join(out, f)):
                os.remove(os.path.join(out, f))
        shutil.rmtree(os.path.join(out, n), ignore_errors=True)
    mp = os.path.join(out, 'metrics.json')
    if os.path.exists(mp):
        m = json.load(open(mp))
        json.dump({k: v for k, v in m.items() if k not in names}, open(mp, 'w'), indent=1)


def prepare_worktree(m, commit, workdir):
    """The milestone's sources at its commit (plus its patches) in a worktree under workdir, built; returns its
    build directory"""
    wt = os.path.join(workdir, m['label'])
    if not os.path.isdir(os.path.join(wt, '.git')) and not os.path.isfile(os.path.join(wt, '.git')):
        os.makedirs(workdir, exist_ok=True)
        run(['git', 'worktree', 'add', '--detach', '-f', wt, commit], cwd=ROOT)
    else:
        for sm in SUBMODULES:          # (the links are not part of the commit: git would restore the empty folders)
            if os.path.islink(os.path.join(wt, sm)):
                os.remove(os.path.join(wt, sm))
        run(['git', 'reset', '--hard', '-q'], cwd=wt)
        run(['git', 'checkout', '-q', '--detach', commit], cwd=wt)
    for p in m.get('patches', []):
        run(['git', 'cherry-pick', '--no-commit', p], cwd=wt)
    # the submodules: the same commits as the current checkout's along this history, linked instead of cloned
    for sm in SUBMODULES:
        dst = os.path.join(wt, sm)
        if os.path.isdir(dst) and not os.path.islink(dst) and not os.listdir(dst):
            os.rmdir(dst)
        if not os.path.exists(dst):
            os.symlink(os.path.join(ROOT, sm), dst)
    build = os.path.join(wt, 'build')
    # (configured every time: the configuration copies the commit's assets into the build, replacing what an
    # earlier run may have overlaid)
    run(['cmake', '-S', wt, '-B', build])
    print(f'  building {m["label"]} ({commit[:7]}{" + " + ", ".join(m["patches"]) if m.get("patches") else ""})')
    run(['cmake', '--build', build, '-j', str(os.cpu_count() or 4)])
    return build


def overlay_assets(commit, build):
    """The same content in every version, so that only the code differs:
    - the current version of the textures, models and fonts that the commit also has but that changed since (the
      commit's scene.json and shaders stay its own);
    - the local scene (assets/scene.local.json and the files it uses: git-ignored, so in no commit), which the
      current checkout loads: without it the older versions would miss its characters and props"""
    changed = git('diff', '--name-only', '--no-renames', commit, '--', *ASSET_DIRS).splitlines()
    local = git('ls-files', '--others', '--ignored', '--exclude-standard', '--', 'assets').splitlines()
    n = 0
    for f in changed + local:
        src, dst = os.path.join(ROOT, f), os.path.join(build, f)
        if os.path.isfile(src) and (os.path.exists(dst) or f in local):
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(src, dst)
            n += 1
    return n


def cmd_history(a):
    hist = json.load(open(a.manifest))
    shots = json.load(open(a.shots))
    milestones = hist['milestones']
    if a.labels:
        wanted = a.labels.split(',')
        milestones = [m for m in milestones if m['label'] in wanted]
        if len(milestones) != len(wanted):
            sys.exit(f'unknown labels: {set(wanted) - {m["label"] for m in milestones}}')
    workdir = os.path.expanduser(a.workdir)
    t0 = datetime.datetime.now()
    for m in milestones:
        print(f'{m["label"]}: {m.get("about", "")}')
        if m['commit'] == 'worktree':
            run(['cmake', '--build', os.path.join(ROOT, 'build'), '-j', str(os.cpu_count() or 4)])
            info = {'commit': git('rev-parse', 'HEAD'), 'describe': git('describe', '--always', '--tags'),
                    'dirty': bool(git('status', '--porcelain', '--untracked-files=no'))}
            run_capture(m['label'], shots, os.path.join(ROOT, 'build'), a, info)
            continue
        commit = git('rev-parse', m['commit'])
        build = prepare_worktree(m, commit, workdir)
        info = {'commit': commit, 'describe': git('describe', '--always', '--tags', commit),
                'patches': m.get('patches', []), 'assets': a.assets, 'dirty': False}
        if a.assets == 'current':
            info['assets_overlaid'] = overlay_assets(commit, build)
        else:
            # (exactly as committed: without the local scene an earlier run may have laid over the build)
            for f in git('ls-files', '--others', '--ignored', '--exclude-standard', '--', 'assets').splitlines():
                if os.path.isfile(os.path.join(build, f)):
                    os.remove(os.path.join(build, f))
        skip = unsupported(shots, known_settings(commit))
        run_capture(m['label'], shots, build, a, info)
        if skip:
            remove_items(m['label'], skip)
            print(f'  {len(skip)} variants/paths removed (settings this version does not have)')
    minutes = (datetime.datetime.now() - t0).total_seconds() / 60
    captured = [m['label'] for m in hist['milestones'] if is_capture(m['label'])]
    if len(captured) > 1:
        page = build_explorer(captured, os.path.join(CAPTURES, 'progression'))
        print(f'history: {len(milestones)} versions in {minutes:.0f} min; the progression of the {len(captured)} '
              f'captured versions: {os.path.relpath(page, ROOT)}')
    else:
        print(f'history: {len(milestones)} versions in {minutes:.0f} min')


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
    out = a.out or os.path.join(CAPTURES, 'progression')
    page = build_explorer(a.labels, out)
    print(f'{len(a.labels)} versions -> {os.path.relpath(page, ROOT)}')
    if a.strips:
        write_strips(a.labels, out)


def write_strips(labels, out):
    """For each shot, one JPEG strip with the versions in order (small images for a document or a README)"""
    from PIL import Image, ImageDraw
    os.makedirs(out, exist_ok=True)
    common = set(shot_images(labels[0]))
    for l in labels[1:]:
        common &= set(shot_images(l))
    metrics = [load_metrics(l) for l in labels]
    for n in sorted(common):
        ims = [Image.open(os.path.join(CAPTURES, l, n + '.png')).convert('RGB') for l in labels]
        w = 640
        ims = [im.resize((w, int(im.height * w / im.width))) for im in ims]
        h = ims[0].height
        strip = Image.new('RGB', (len(ims) * (w + 6), h + 34), (20, 20, 20))
        dr = ImageDraw.Draw(strip)
        for i, (im, l, m) in enumerate(zip(ims, labels, metrics)):
            strip.paste(im, (i * (w + 6), 34))
            dr.text((i * (w + 6) + 8, 10), f'{i + 1}. {l}   {timing_cell(m.get(n))}', fill=(230, 230, 230))
        strip.save(os.path.join(out, n + '.jpg'), quality=90)
    print(f'{len(common)} strips -> {os.path.relpath(out, ROOT)}')


# ------------------------------------------------------------------------------------------------------- explorer
EXPLORER = os.path.join(ROOT, 'tools', 'capture', 'explorer.html')


def is_capture(label):
    d = os.path.join(CAPTURES, label)
    return os.path.isdir(d) and (os.path.exists(os.path.join(d, 'metrics.json')) or
                                 os.path.exists(os.path.join(d, 'info.json')))


def explorer_data(labels, out):
    """The images and videos of some captures as a matrix: per shot (or path), per version (label), per variant.
    The files are referenced relative to the page in out/"""
    from urllib.parse import quote
    about = {}
    if os.path.exists(DEFAULT_HISTORY):
        about = {m['label']: m.get('about', '') for m in json.load(open(DEFAULT_HISTORY))['milestones']}
    groups, order = {}, []          # id -> group; ids in order of appearance

    def group(gid, kind, d=None):
        if gid not in groups:
            groups[gid] = {'id': gid, 'kind': kind, 'sun': None, 'shows': [], 'members': [{'suffix': '', 'settings': {}}],
                           'cells': {}}
            order.append(gid)
        g = groups[gid]
        if d:                       # the newest definition wins (the labels go from the oldest to the newest)
            g['sun'] = d.get('sun', g['sun'])
            g['shows'] = d.get('shows', g['shows'])
        return g

    def member(g, suffix, settings):
        for m in g['members']:
            if m['suffix'] == suffix:
                if settings:
                    m['settings'] = settings
                return
        g['members'].append({'suffix': suffix, 'settings': settings or {}})

    columns = []
    newest_first = list(reversed(labels))
    shot_lists = {}
    for l in labels:
        p = os.path.join(CAPTURES, l, 'shots.json')
        shot_lists[l] = json.load(open(p)) if os.path.exists(p) else {}
    # the groups in the order of the newest shot list, then whatever older ones add
    for l in newest_first:
        for sh in shot_lists[l].get('shots', []):
            group(sh['name'], 'shot')
    path_names = set()
    for l in labels:
        path_names |= {p['name'] for p in shot_lists[l].get('paths', [])}
        path_names |= {f[:-4] for f in os.listdir(os.path.join(CAPTURES, l)) if f.endswith('.mp4')}

    def path_root(name):            # pan_glitter_sunset_box -> (pan_glitter_sunset, box)
        roots = [p for p in path_names if name.startswith(p + '_')]
        if not roots:
            return name, ''
        r = min(roots, key=len)
        return r, name[len(r) + 1:]

    for l in labels:
        d = os.path.join(CAPTURES, l)
        info = json.load(open(os.path.join(d, 'info.json'))) if os.path.exists(os.path.join(d, 'info.json')) else {}
        columns.append({'label': l, 'about': about.get(l, ''), 'describe': info.get('describe', ''),
                        'dirty': info.get('dirty', False), 'patches': info.get('patches', []),
                        'date': info.get('date', ''), 'size': info.get('size', '')})
        metrics = load_metrics(l)
        defs = {sh['name']: sh for sh in shot_lists[l].get('shots', [])}
        pdefs = {p['name']: p for p in shot_lists[l].get('paths', [])}
        url = lambda f: quote(os.path.relpath(os.path.join(d, f), out).replace(os.sep, '/'))
        for n in shot_images(l):
            base, _, suffix = n.partition('__')
            sh = defs.get(base)
            g = group(base, 'shot', sh)
            settings = next((v.get('settings', {}) for v in (sh or {}).get('variants', []) if v['suffix'] == suffix), {})
            member(g, suffix, settings)
            g['cells'].setdefault(l, {})[suffix] = {'src': url(n + '.png'), 'm': metrics.get(n)}
        for f in sorted(os.listdir(d)):
            if not f.endswith('.mp4'):
                continue
            name = f[:-4]
            root, suffix = path_root(name)
            g = group(root, 'path', pdefs.get(root))
            member(g, suffix, pdefs.get(name, {}).get('settings', {}))
            if not suffix and name in pdefs:
                g['members'][0]['settings'] = pdefs[name].get('settings', {})
            g['cells'].setdefault(l, {})[suffix] = {'src': url(f), 'm': metrics.get(name)}
    # the variants in the order of the newest shot list (the default first)
    ranks = {}
    for l in labels:                # (the newest definition last: it wins)
        for sh in shot_lists[l].get('shots', []):
            ranks[sh['name']] = {v['suffix']: i for i, v in enumerate(sh.get('variants', []))}
    for gid, g in groups.items():
        rank = ranks.get(gid, {})
        g['members'].sort(key=lambda m: (0, 0, '') if not m['suffix'] else (1, rank.get(m['suffix'], 999), m['suffix']))
    gl = [groups[i] for i in order if groups[i]['cells']]
    gl.sort(key=lambda g: g['kind'] == 'path')     # (stable) the shots, then the paths
    for g in gl:
        g['search'] = ' '.join([g['id'], *g['shows'], *(m['suffix'] for m in g['members'])]).lower()
    size = next((c['size'] for c in reversed(columns) if c['size']), '1920x1080')
    w, h = (int(x) for x in size.split('x'))
    return {'columns': columns, 'groups': gl, 'width': w, 'height': h, 'axis': 'versions' if len(labels) > 1 else 'variants'}


def build_explorer(labels, out, title=None):
    """An HTML page to explore some captures: per shot, its versions and variants with flip, slider, difference,
    side-by-side and grid views, synchronized zoom (pixel-exact) and the timings. Returns its path"""
    for l in labels:
        if not is_capture(l):
            sys.exit(f'no capture {l} in {os.path.relpath(CAPTURES, ROOT)}/')
    os.makedirs(out, exist_ok=True)
    data = explorer_data(labels, out)
    data['title'] = title or (labels[0] if len(labels) == 1 else 'Progression')
    data['subtitle'] = (f'{len(labels)} versions: {labels[0]} → {labels[-1]}' if len(labels) > 1 else
                        ' · '.join(x for x in (data['columns'][0]['describe'], data['columns'][0]['date'].replace('T', ' ')) if x))
    page = open(EXPLORER).read()
    js = json.dumps(data, separators=(',', ':')).replace('</', '<\\/')
    page = page.replace('__TITLE__', html.escape(data['title'])).replace('__DATA__', js)
    path = os.path.join(out, 'index.html')
    open(path, 'w').write(page)
    return path


def cmd_view(a):
    out = a.out or os.path.join(CAPTURES, a.label)
    print(f'{a.label} -> {os.path.relpath(build_explorer([a.label], out), ROOT)}')


def cmd_pages(a):
    """The pages of captures that already exist: each capture's own page, and the progression of the versions of
    history.json that have been captured"""
    labels = a.labels.split(',') if a.labels else sorted(l for l in os.listdir(CAPTURES) if is_capture(l))
    for l in labels:
        print(f'  {l}: {os.path.relpath(build_explorer([l], os.path.join(CAPTURES, l)), ROOT)}')
    hist = [m['label'] for m in json.load(open(a.manifest))['milestones'] if is_capture(m['label'])]
    if not a.labels and len(hist) > 1:
        page = build_explorer(hist, os.path.join(CAPTURES, 'progression'))
        print(f'  progression ({len(hist)} versions): {os.path.relpath(page, ROOT)}')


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
    g.add_argument('--strips', action='store_true', help='also the JPEG strips (one per shot, 640 px per version)')
    w = sub.add_parser('view'); w.add_argument('label'); w.add_argument('--out')
    pg = sub.add_parser('pages'); pg.add_argument('--labels', help='comma-separated (default: every capture, and the progression)')
    pg.add_argument('--manifest', default=DEFAULT_HISTORY)
    v = sub.add_parser('video'); v.add_argument('label'); v.add_argument('--gif', type=int, default=0, metavar='WIDTH')
    h = sub.add_parser('history')
    h.add_argument('--manifest', default=DEFAULT_HISTORY); h.add_argument('--shots', default=DEFAULT_SHOTS)
    h.add_argument('--labels', help='comma-separated: only these versions (default: all of the manifest)')
    h.add_argument('--assets', choices=['current', 'commit'], default='current',
                   help='current (default): the textures and models of the current checkout in every version, so '
                        'that only the code differs; commit: each version with its own')
    h.add_argument('--workdir', default='~/.cache/cg-capture-history',
                   help='where the worktrees and their builds are kept (a Linux folder: faster than /mnt/c)')
    h.add_argument('--size', default='1920x1080'); h.add_argument('--only'); h.add_argument('--timeout', type=int, default=3600)
    h.add_argument('--no-video', action='store_true'); h.add_argument('--gif', type=int, default=0, metavar='WIDTH')
    h.add_argument('--keep-frames', action='store_true')
    a = p.parse_args()
    {'run': cmd_run, 'compare': cmd_compare, 'progression': cmd_progression, 'view': cmd_view, 'pages': cmd_pages,
     'video': lambda a: make_videos(a.label, None, a.gif), 'history': cmd_history}[a.cmd](a)


if __name__ == '__main__':
    main()
