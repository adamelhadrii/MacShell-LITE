#!/usr/bin/env python3
"""Index wallpapers for the picker: colour, brightness, tags and a still frame for videos.

usage: wallindex.py FILE...      prints one JSON object {path: {...}} on stdout.
Results are cached in ~/.cache/macshell/wallindex.json (keyed by path + mtime).
"""
import colorsys, hashlib, json, math, os, re, subprocess, sys

CACHE = os.path.expanduser("~/.cache/macshell")
VIDEO = (".mp4", ".webm", ".mkv", ".mov", ".m4v")
NAMES = [(15, "red"), (42, "orange"), (68, "yellow"), (165, "green"), (200, "teal"),
         (255, "blue"), (290, "purple"), (342, "pink"), (361, "red")]


def key_of(path):  # same key as macshell-setwall.sh, so cached frames are shared
    return hashlib.md5(f"{path}:{int(os.stat(path).st_mtime)}".encode()).hexdigest()[:16]


def still_of(path, key):
    out = os.path.join(CACHE, "frames", key + ".png")
    if not (os.path.exists(out) and os.path.getsize(out)):
        os.makedirs(os.path.dirname(out), exist_ok=True)
        for seek in (["-ss", "1"], []):
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", *seek, "-i", path, "-frames:v", "1", out],
                           stdin=subprocess.DEVNULL, check=False)
            if os.path.exists(out) and os.path.getsize(out):
                break
    return out


def analyse(pixels):
    bins = [[0.0, 0.0, 0.0] for _ in range(36)]  # weight, sum cos, sum sin
    lum = sat_sum = 0.0
    n = len(pixels) // 3
    for i in range(0, n * 3, 3):
        r, g, b = (pixels[i] / 255, pixels[i + 1] / 255, pixels[i + 2] / 255)
        lum += 0.2126 * r + 0.7152 * g + 0.0722 * b
        h, s, v = colorsys.rgb_to_hsv(r, g, b)
        w = (s * s) * v
        sat_sum += s * v
        slot = bins[int(h * 36) % 36]
        slot[0] += w
        slot[1] += w * math.cos(h * math.tau)
        slot[2] += w * math.sin(h * math.tau)
    lum /= max(n, 1)
    best = max(range(36), key=lambda i: bins[i][0] + 0.5 * (bins[i - 1][0] + bins[(i + 1) % 36][0]))
    near = [bins[best - 1], bins[best], bins[(best + 1) % 36]]
    hue = (math.atan2(sum(b[2] for b in near), sum(b[1] for b in near)) / math.tau) % 1.0
    if sat_sum / max(n, 1) < 0.08:
        return lum, -1.0, "mono", "#8e8e93"
    r, g, b = colorsys.hls_to_rgb(hue, 0.58, 0.78)
    deg = hue * 360
    name = next(label for limit, label in NAMES if deg < limit)
    return lum, deg, name, "#%02x%02x%02x" % (round(r * 255), round(g * 255), round(b * 255))


def entry(path):
    key = key_of(path)
    video = path.lower().endswith(VIDEO)
    still = still_of(path, key) if video else path
    raw = subprocess.run(["magick", still + "[0]", "-resize", "40x24!", "-alpha", "off", "-colorspace", "sRGB",
                          "-depth", "8", "rgb:-"], capture_output=True, check=True).stdout
    lum, hue, color, accent = analyse(raw)
    tags = [color, "dark" if lum < 0.42 else "light"]
    if video:
        tags.append("animated")
    folder = os.path.basename(os.path.dirname(path))
    if folder.lower() not in ("wallpapers", "videos", "pictures", ""):
        tags.append(folder.lower())
    stem = os.path.splitext(os.path.basename(path))[0].lower()
    tags += [w for w in re.split(r"[^a-z0-9]+", stem) if w in ("dawn", "day", "dusk", "night")]
    return {"key": key, "video": video, "still": still, "lum": round(lum, 3), "hue": round(hue, 1),
            "color": color, "accent": accent, "tags": list(dict.fromkeys(tags))}


def main():
    os.makedirs(CACHE, exist_ok=True)
    store = os.path.join(CACHE, "wallindex.json")
    try:
        with open(store) as fh:
            cache = json.load(fh)
    except (OSError, ValueError):
        cache = {}
    out = {}
    for path in sys.argv[1:]:
        try:
            old = cache.get(path)
            if old and old["key"] == key_of(path) and os.path.exists(old["still"]):
                out[path] = old
            else:
                out[path] = cache[path] = entry(path)
        except Exception as err:  # one broken file must not hide the others
            print(f"wallindex: {path}: {err}", file=sys.stderr)
    with open(store + ".part", "w") as fh:
        json.dump(cache, fh)
    os.replace(store + ".part", store)
    print(json.dumps(out))


if __name__ == "__main__":
    main()
