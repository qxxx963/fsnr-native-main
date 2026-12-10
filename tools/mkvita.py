#!/usr/bin/env python3
"""Build the PS Vita data set from the extracted game (tools/fpd.py output, one dir per archive).

usage: mkvita.py <extract dir> <out dir> [-j N] [--no-movies] [--no-images]

out/vita.pak    every file + inner-pack asset the engine reads, decrypted, in one flat archive
                (engine/src/vfs.cpp Vfs::mountPak). Images >= 64 px are halved: the logical
                layout is 1920x1080 and the panel 960x544, so nothing visible is lost; the
                original (design) size is stored so the engine keeps drawing at the same size.
out/movie/*.mp4 OP / logo movies as 960x540 H.264 (no audio: the .fcd soundtrack in the pak is
                played by the mixer) for the Vita's hardware decoder (SceAvPlayer).
Copy out/* plus fsnr.keys to ux0:data/fsnr/.
"""
import argparse, io, os, struct, subprocess, sys, tempfile
from concurrent.futures import ProcessPoolExecutor
from PIL import Image

ORDER = ['boot', 'smashboot', 'pldep', 'pack00d', 'pack00m', 'pack01d', 'pack10d', 'pack11d', 'pack12d',
         'patch00d', 'patch00m', 'patch01d']          # engine mount order: later overrides earlier
MOVIES = {'root/data/opv/op01.ogv': 'op01', 'root/data/opv/op02.ogv': 'op02', 'root/data/opv/op03.ogv': 'op03',
          'root/logomv_h.ogv': 'logomv_h'}
# sources for the re-encode: the 1080p masters downscale better than the 720p files
MOVIE_SRC = {'op01': 'root/data/opv/op01h.ogv', 'op02': 'root/data/opv/op02h.ogv', 'op03': 'root/data/opv/op03h.ogv',
             'logomv_h': 'root/logomv_h.ogv'}
THUMB_AT = 20.0                                         # Movie::frameAt(stem, 20 s) for the gallery buttons
MIN_DIM = 64


def shrink(data, ext):
    """-> (bytes, ow, oh); ow = 0 when stored unchanged"""
    try:
        im = Image.open(io.BytesIO(data)); im.load()
    except Exception:
        return data, 0, 0
    w, h = im.size
    if w < MIN_DIM or h < MIN_DIM:
        return data, 0, 0
    if im.mode not in ('RGB', 'RGBA'):
        im = im.convert('RGBA' if ('transparency' in im.info or im.mode in ('LA', 'PA', 'P')) else 'RGB')
    im = im.resize(((w + 1) // 2, (h + 1) // 2), Image.LANCZOS)   # Pillow resamples RGBA premultiplied
    o = io.BytesIO()
    if ext == 'webp':
        im.save(o, 'WEBP', quality=90, method=4, alpha_quality=100)
    else:
        im.save(o, 'PNG', compress_level=6)
    return o.getvalue(), w, h


def job(args):
    kind, key, ext, path, off, size = args
    with open(path, 'rb') as f:
        f.seek(off); data = f.read(size)
    if ext in ('png', 'webp'):
        data, ow, oh = shrink(data, ext)
    else:
        ow = oh = 0
    return kind, key, ext, data, ow, oh


def collect(src):
    files, assets = {}, {}
    for ar in ORDER:
        base = os.path.join(src, ar)
        if not os.path.isdir(base): print('missing', base, file=sys.stderr); continue
        for dp, _, fns in os.walk(base):
            for fn in fns:
                full = os.path.join(dp, fn); rel = os.path.relpath(full, base).replace(os.sep, '/')
                if rel.startswith('pack/'):
                    if fn.startswith('fileinfo_') and fn.endswith('.txt'):
                        for line in open(full, encoding='utf-8'):
                            p = line.rstrip('\n').split('::')
                            if len(p) < 8: continue
                            dat = os.path.join(base, 'pack', p[2])
                            if not os.path.exists(dat) or p[1] == 'ogv': continue   # movie thumbs: unused
                            sc = float(p[7]) if p[7] else 1.0
                            assets[(p[0].lower(), p[1])] = (dat, int(p[3]), int(p[4]), sc if sc > 0 else 1.0)
                    continue
                if rel.endswith('.ogv') or rel.endswith('.mkv'): continue   # movies go to movie/*.mp4
                files[rel] = full
    return files, assets


def ffmpeg(*a):
    subprocess.run(['ffmpeg', '-v', 'error', '-y', *a], check=True)


def movies(src, out, extra):
    os.makedirs(os.path.join(out, 'movie'), exist_ok=True)
    for stem, rel in MOVIE_SRC.items():
        path = next((os.path.join(src, ar, rel) for ar in reversed(ORDER) if os.path.exists(os.path.join(src, ar, rel))), None)
        if not path: print('movie source missing:', rel, file=sys.stderr); continue
        dst = os.path.join(out, 'movie', stem + '.mp4')
        if not os.path.exists(dst):
            print('encode', stem, flush=True)
            ffmpeg('-i', path, '-an', '-vf', 'scale=960:540:flags=lanczos', '-c:v', 'libx264', '-profile:v', 'main',
                   '-level', '3.1', '-preset', 'slow', '-crf', '20', '-pix_fmt', 'yuv420p', '-movflags', '+faststart', dst)
        if stem.startswith('op'):                       # gallery button picture (PC: frame at 20 s of the 720p file)
            with tempfile.TemporaryDirectory() as td:
                t = os.path.join(td, 't.png')
                src720 = path.replace('h.ogv', '.ogv')
                # the engine decodes sequentially and shows the last frame with index*dur <= 20 s (ogg -ss seeks elsewhere)
                n = int(THUMB_AT * 24000 / 1001)
                ffmpeg('-i', src720 if os.path.exists(src720) else path, '-vf', f'select=eq(n\\,{n}),scale=640:360:flags=lanczos',
                       '-frames:v', '1', t)
                extra['root/data/opv/%s.thumb.png' % stem] = (open(t, 'rb').read(), 1280, 720)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('src'); ap.add_argument('out')
    ap.add_argument('-j', type=int, default=os.cpu_count())
    ap.add_argument('--no-movies', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    files, assets = collect(a.src)
    print(f'{len(files)} files, {len(assets)} assets', flush=True)
    extra = {}
    if not a.no_movies: movies(a.src, a.out, extra)

    jobs = [('f', rel, rel.rsplit('.', 1)[-1].lower(), p, 0, os.path.getsize(p)) for rel, p in files.items()]
    jobs += [('a', k, k[1], v[0], v[1], v[2]) for k, v in assets.items()]
    jobs.sort(key=lambda j: (j[3], j[4]))               # sequential reads per source file
    findex, aindex = [], []
    tmp = os.path.join(a.out, 'vita.pak.part')
    with open(tmp, 'wb') as o, ProcessPoolExecutor(a.j) as ex:
        o.write(b'\0' * 28)
        def put(data):
            off = o.tell(); o.write(data); return off
        n = 0; saved = 0
        for kind, key, ext, data, ow, oh in ex.map(job, jobs, chunksize=64):
            off = put(data)
            if kind == 'f': findex.append((key, off, len(data), ow, oh))
            else: aindex.append((key[0], key[1], off, len(data), assets[key][3], ow, oh))
            n += 1
            if n % 5000 == 0: print(f'  {n}/{len(jobs)}  {o.tell() / 1e9:.2f} GB', flush=True)
        for rel, (data, ow, oh) in extra.items():
            findex.append((rel, put(data), len(data), ow, oh))
        io_ = o.tell()
        for rel, off, size, ow, oh in findex:
            b = rel.encode('utf-8'); o.write(struct.pack('<H', len(b)) + b + struct.pack('<QIHH', off, size, ow, oh))
        for name, ext, off, size, sc, ow, oh in aindex:
            b = name.encode('utf-8'); e = ext.encode()
            o.write(struct.pack('<H', len(b)) + b + struct.pack('<B', len(e)) + e + struct.pack('<QIfHH', off, size, sc, ow, oh))
        o.seek(0)
        o.write(b'FSNRVPAK' + struct.pack('<IIIQ', 1, len(findex), len(aindex), io_))
    os.replace(tmp, os.path.join(a.out, 'vita.pak'))
    print('done:', os.path.join(a.out, 'vita.pak'), f'{os.path.getsize(os.path.join(a.out, "vita.pak")) / 1e9:.2f} GB')


if __name__ == '__main__':
    main()
