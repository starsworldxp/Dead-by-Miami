"""Paints the 16 surface materials the baker lays over every map (4 m x 4 m each, all tile) into one 2048 x 2048 sheet.
   Mid grey means "leave the paint alone": the game doubles the sheet and multiplies it in.   usage: mats.py out.rgba [preview.png] [station]"""
import sys, numpy as np
N = 496; PAD = 8; rng = np.random.default_rng(11)
Y, X = np.mgrid[0:N, 0:N] / N                                   # 0..1 across 4 m
def noise(f, seed, fy=None):                                    # smooth tiling noise, f cells across
    fy = fy or f; r = np.random.default_rng(seed).random((fy, f)); x, y = X * f, Y * fy; i, j = x.astype(int), y.astype(int); a, b = x - i, y - j
    a, b = a * a * (3 - 2 * a), b * b * (3 - 2 * b); g = lambda p, q: r[(j + q) % fy, (i + p) % f]
    return (g(0, 0) * (1 - a) + g(1, 0) * a) * (1 - b) + (g(0, 1) * (1 - a) + g(1, 1) * a) * b
def fbm(f, seed, o=5, fy=None):
    s, a, t = 0, .5, 0
    for k in range(o): s = s + a * noise(min(N, f << k), seed + k * 17, min(N, fy << k) if fy else None); t += a; a *= .55
    return s / t
def relief(h, k): return (np.roll(h, 1, 0) - np.roll(h, -1, 0)) * k + (np.roll(h, 1, 1) - np.roll(h, -1, 1)) * k * .6      # lit from the top left
def grey(v): return np.repeat(np.clip(v, 0, 1)[..., None], 3, 2)
def mix(a, b, m): return a * (1 - m[..., None]) + b * m[..., None]
def sm(x, a, b): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def tint(v, r, g, b): return np.stack([v * r, v * g, v * b], 2)
def cracks(f, seed, w=.018): n = fbm(f, seed, 6); return 1 - sm(np.abs(n - .5), 0, w)
def voro(n, seed, sx=1):                                        # cell pattern: distance to nearest and to the border, and the cell's own number
    r = np.random.default_rng(seed); p = r.random((n, 2)); v = r.random(n); d = np.full((3, N, N), 9.); d[2] = 0
    for k in range(n):
        dx = np.abs(X - p[k, 0]); dy = np.abs(Y - p[k, 1]); q = np.hypot(np.minimum(dx, 1 - dx) * sx, np.minimum(dy, 1 - dy)); near = q < d[0]
        d[1] = np.where(near, d[0], np.minimum(d[1], q)); d[2] = np.where(near, v[k], d[2]); d[0] = np.where(near, q, d[0])
    return d[0], d[1] - d[0], d[2]
fine = rng.random((N, N)) - .5; T = []
# 0 paint: scuffs and faint grain
p = .5 + .07 * (fbm(6, 1) - .5) + .03 * fine + .035 * (noise(220, 5, 12) - .5) - .05 * sm(fbm(9, 3, 6), .58, .80); T.append(grey(p))
# 1 brick
def bricks(nx, ny, gap, seed):
    row = (Y * ny).astype(int); u = X * nx + (row % 2) * .5; col = u.astype(int) % nx; fx, fy = u % 1, (Y * ny) % 1
    ex = np.minimum(fx, 1 - fx) / nx * ny; ey = np.minimum(fy, 1 - fy); w = fbm(40, seed, 3) * .06; e = np.minimum(ex, ey) - w; r = np.random.default_rng(seed).random((ny, nx, 2)); return sm(e, gap * .4, gap * 1.5), r[row, col, 0], r[row, col, 1]
face, r1, r2 = bricks(16, 48, .13, 2); h = face * (1 + .3 * fbm(50, 8, 3)); b = .44 + .17 * (r1 - .5) + .10 * (fbm(30, 9) - .5) + .05 * fine
c = mix(tint(np.full((N, N), .60), 1, .98, .93) * (1 + .25 * fine[..., None]), tint(b, 1.06, .97, .92), face); c = c + relief(h, .11)[..., None]; c *= (1 - .30 * sm(fbm(4, 12), .55, .75))[..., None]; c = np.where((r2 > .95)[..., None], c * .72, c); T.append(c)
# 2 poured concrete: board joints, tie holes, streaks
e = np.minimum(np.abs(((X * 2) % 1) - .5), np.abs(((Y * 2) % 1) - .5)); joint = 1 - sm(.5 - np.maximum(np.abs(((X * 2) % 1) - .5), np.abs(((Y * 2) % 1) - .5)), .002, .008)
hx, hy = ((X * 4 + .5) % 1) - .5, ((Y * 4 + .5) % 1) - .5; hx, hy = ((X * 2) % 1), ((Y * 2) % 1); holes = sum((np.hypot(hx - a, hy - b) < .018) for a in (.2, .8) for b in (.2, .8)) * 1.
streak = sm(noise(60, 21, 2) * .6 + noise(140, 22, 3) * .4, .55, .85); c = .52 + .17 * (fbm(5, 20, 6) - .5) + .05 * fine - .12 * streak - .20 * joint - .28 * holes - .22 * cracks(4, 24, .008) + relief(fbm(60, 23, 3), .25); T.append(tint(c, 1.01, 1, .97))
# 3 old plaster: peeling patches, hairline cracks
pn = fbm(5, 31, 6); peel = sm(pn, .635, .65); edge = sm(pn, .61, .635) - peel; c = .53 + .09 * (fbm(7, 32) - .5) + .05 * fine + relief(fbm(70, 33, 3), .22) - .17 * cracks(5, 34, .007) - .08 * streak; c = tint(c, 1, 1, .985); c = mix(c, tint(.40 + .12 * (fbm(50, 35) - .5), 1.03, .97, .90), peel * .85) + (edge * .07)[..., None]; T.append(c)
# 4 asphalt
st, bd, vv = voro(900, 41); c = .46 + .14 * (fbm(5, 42, 6) - .5) + .20 * fine + .09 * (vv - .5) - .24 * cracks(4, 43, .010) + .05 * relief(fbm(120, 44, 2), 1); c = np.where(fbm(3, 46, 4) > .66, c * .82, c); T.append(grey(c))
# 5 sand and dirt: ripples, pebbles
rp = np.sin((Y * 22 + 1.2 * noise(5, 51) + .5 * noise(11, 52)) * 2 * np.pi); pb, _, pv = voro(260, 53); peb = (pb < .006 + .006 * pv) * 1.; c = .51 + .035 * rp * sm(fbm(3, 54), .4, .6) + .13 * (fbm(8, 55, 6) - .5) + .11 * fine + .16 * peb * (pv - .4) - .10 * ((np.roll(peb, 3, 0) - peb) > 0); T.append(tint(c, 1.03, 1, .93))
# 6 grass: blades and worn earth
bl = sum(noise(200, 60 + k, 50) * w for k, w in ((0, .5), (1, .5))); c = .47 + .42 * (bl - .5) + .20 * (fbm(9, 63) - .5) + .10 * fine; bare = sm(fbm(5, 64, 6), .58, .74); T.append(mix(tint(c, .97, 1.04, .88), tint(.50 + .13 * fine + .1 * (fbm(20, 65) - .5), 1.14, .96, .80), bare * .6))
# 7 planks, along U
k = 16; row = (Y * k).astype(int); off = np.random.default_rng(7).random(k)[row]; pl = ((X + off) * 2); col = pl.astype(int) % 2; r = np.random.default_rng(71).random((k, 2))[row, col]; fy = (Y * k) % 1; gap = 1 - sm(np.minimum(fy, 1 - fy), .02, .09) * sm(np.minimum(pl % 1, 1 - pl % 1), .001, .005)
g = noise(8, 72, 248) * .5 + noise(24, 73, 248) * .5; c = .52 + .20 * (r - .5) + .22 * (g - .5) + .05 * fine - .34 * gap - .10 * sm(fbm(6, 74), .58, .72) ; nail = (np.hypot(((pl % 1) - .02) * 2, (fy - .5) / k * 1) < .006); T.append(tint(np.where(nail, .25, c), 1.02, 1, .95))
# 8 corrugated iron, ribs upright
rib = np.sin(X * 40 * 2 * np.pi); rust = sm(fbm(5, 81, 6) * .7 + noise(60, 82, 3) * .3, .55, .68); c = .50 + .13 * rib + .07 * (fbm(8, 83) - .5) + .04 * fine; seam = 1 - sm(np.abs(((Y * 2) % 1) - .5), .003, .008); c = c - .2 * seam; T.append(mix(tint(c, .98, 1, 1.02), tint(c * .82, 1.22, .90, .70), rust * .55))
# 9 steel plates: seams, rivets, rust runs
px, py = (X * 2) % 1, (Y * 4) % 1; d = np.minimum(np.minimum(px, 1 - px) * 2, np.minimum(py, 1 - py)); seam = 1 - sm(d, .012, .03); rx = ((X * 32) % 1) - .5; riv = (np.hypot(rx / 32, (np.minimum(py, 1 - py) - .09) / 4) < .0032) * 1.; rust = sm(fbm(6, 91, 6) * .55 + noise(90, 92, 4) * .45, .56, .72); pr = np.random.default_rng(93).random((4, 2))[(Y * 4).astype(int), (X * 2).astype(int)]
c = .51 + .07 * (pr - .5) + .06 * (fbm(9, 94) - .5) + .04 * fine + .05 * (noise(6, 95, 240) - .5) - .24 * seam + .16 * riv - .12 * np.roll(riv, 2, 0); T.append(mix(tint(c, .99, 1, 1.02), tint(c * .80, 1.24, .89, .68), rust * .5))
# 10 roof shingles
ny, nx = 20, 16; row = (Y * ny).astype(int); u = X * nx + (row % 2) * .5; fy, fx = (Y * ny) % 1, u % 1; r = np.random.default_rng(101).random((ny, nx))[row, u.astype(int) % nx]; c = .52 + .16 * (r - .5) + .11 * fine + .12 * (fbm(5, 102) - .5) - .30 * (1 - sm(1 - fy, .0, .16)) - .22 * (1 - sm(np.minimum(fx, 1 - fx), .01, .05)) + .06 * fy; T.append(grey(c))
# 11 paving slabs
n = 8; fx, fy = (X * n) % 1, (Y * n) % 1; d = np.minimum(np.minimum(fx, 1 - fx), np.minimum(fy, 1 - fy)) - .012 * fbm(60, 111, 2); r = np.random.default_rng(112).random((n, n))[(Y * n).astype(int), (X * n).astype(int)]; j = 1 - sm(d, .006, .03); c = .52 + .11 * (r - .5) + .14 * (fbm(6, 113, 6) - .5) + .06 * fine + relief(sm(d, 0, .05), .10) - .24 * j - .22 * cracks(4, 114, .007) * (r > .55); T.append(tint(c, 1.01, 1, .97))
# 12 office front: four storeys of four windows, some lit (drawn four times larger than the rest)
fx, fy = (X * 8) % 1, (Y * 4) % 1; r = np.random.default_rng(121).random((4, 8, 3))[(Y * 4).astype(int), (X * 8).astype(int)]; win = ((np.abs(fx - .5) < .36) & (np.abs(fy - .47) < .31)) * 1.; bar = (np.abs(fx - .5) < .02) | (np.abs(fy - .36) < .012); lit = (r[..., 0] > .86) * 1.
wall = .56 + .08 * (fbm(6, 122) - .5) + .04 * fine - .10 * (np.abs(fy - .88) < .03) - .12 * sm(noise(60, 123, 3), .6, .9); pane = .15 + .16 * (1 - fy) + .10 * (r[..., 1] - .5) + .10 * (np.abs(((fx + fy) * 1.3) % 1 - .5) < .1); c = mix(tint(wall, 1.01, 1, .97), tint(pane, .82, 1, 1.18), win * (1 - bar)); c = mix(c, tint(.78 + .16 * r[..., 2], 1.08, .94, .64), win * lit * (1 - bar)); T.append(c)
# 13 snow: drifts and sparkle
c = .505 + .11 * (fbm(4, 131, 6) - .5) + .30 * relief(fbm(7, 132, 5), 1) * 2 + .035 * fine + .10 * (rng.random((N, N)) > .997) - .06 * sm(fbm(10, 133), .6, .75); T.append(tint(c, .985, 1, 1.03))
# 14 rock
d0, d1, v = voro(60, 141, .8); h = fbm(6, 142, 7) + .5 * sm(d1, 0, .05); c = .48 + .16 * (v - .5) + relief(h, 1.1) + .16 * (fbm(18, 143) - .5) + .07 * fine - .20 * (1 - sm(d1, .0, .012)); T.append(tint(c, 1.02, 1, .97))
# 15 leaves and cloth: soft clumps
d0, d1, v = voro(700, 151); c = .46 + .16 * (v - .5) + .14 * sm(.03 - d0, 0, .03) + .22 * (fbm(8, 152) - .5) + .34 * (noise(110, 153) - .5) + .05 * fine; T.append(tint(c, 1, 1.02, .94))
if sys.argv[-1] == 'station':                                   # Last Signal swaps six it does not use for its own
    # 5 ice: deep clear patches, white pressure cracks, scratches
    c = .50 + .16 * (fbm(4, 205, 6) - .5) + .26 * cracks(3, 206, .010) + .18 * cracks(6, 207, .006) + .10 * (noise(3, 208, 180) > .86) * noise(40, 209) + .03 * fine; T[5] = tint(c, .96, 1, 1.05)
    # 6 tread plate: raised diamonds, scuffed, slush in the gaps
    u, v = (X * 32) % 1 - .5, (Y * 32) % 1 - .5; odd = ((X * 32).astype(int) + (Y * 32).astype(int)) % 2; a, b = np.where(odd, u + v, u - v), np.where(odd, u - v, u + v); d = 1 - sm((a / .62) ** 2 + (b / .16) ** 2, .7, 1.1)
    wet = sm(fbm(5, 211, 6), .52, .66); c = .47 + .16 * d + relief(d, .10) + .08 * (fbm(7, 212) - .5) + .04 * fine; T[6] = mix(tint(c, 1, 1, 1.01), tint(.66 + .10 * (fbm(20, 213) - .5), .98, 1, 1.03), wet * .6 * (1 - d * .6))
    # 1 quilted frost
    c = .50 + .20 * (fbm(9, 221, 6) - .5) + .10 * (noise(90, 222) - .5); T[1] = tint(c, .99, 1, 1.02)
    # 10 insulated wall panels 1 m wide: pressed ribs, bolt heads, frost creeping up from the joints
    px, py = (X * 4) % 1, (Y * 2) % 1; j = np.minimum(np.minimum(px, 1 - px), np.minimum(py, 1 - py) * 2); rib = .5 + .5 * np.cos((X * 4 % 1) * 6 * 2 * np.pi); bolt = (np.hypot((px - np.round(px * 1) * 1 + .0) * 1 + np.where(px > .5, .06, -.06), ((Y * 8) % 1 - .5) / 2) < .018) * 1.
    frost = sm(.16 - j + .32 * (fbm(6, 231, 6) - .5), -.02, .16); streak = sm(noise(70, 232, 3), .62, .95); c = .50 + .035 * rib + .07 * (fbm(6, 233) - .5) + .03 * fine - .20 * (1 - sm(j, .008, .024)) + .16 * bolt - .09 * streak; T[10] = mix(tint(c, 1, 1, 1.01), tint(.74 + .12 * (noise(120, 234) - .5), .97, 1, 1.04), frost * .7)
    # 11 lab floor: 50 cm vinyl tiles, scuffs, grime in the joints, boot marks
    fx, fy = (X * 8) % 1, (Y * 8) % 1; d = np.minimum(np.minimum(fx, 1 - fx), np.minimum(fy, 1 - fy)); r = np.random.default_rng(241).random((8, 8))[(Y * 8).astype(int), (X * 8).astype(int)]; c = .53 + .035 * (r - .5) + .05 * (noise(60, 242, 9) - .5) - .16 * (1 - sm(d, .008, .03)) - .10 * sm(fbm(5, 243, 6), .54, .72) - .10 * cracks(5, 244, .006) + .02 * fine; T[11] = tint(c, 1.01, 1, .97)
    # 12 open grating: bearing bars and cross rods over the dark
    gx, gy = np.abs((X * 48) % 1 - .5), np.abs((Y * 16) % 1 - .5); bar = np.maximum(1 - sm(gx, .13, .22), 1 - sm(gy, .07, .12)); ice = sm(fbm(7, 251, 6), .55, .70); T[12] = mix(mix(tint(np.full((N, N), .12), .9, 1, 1.15), tint(.66 + .10 * (fbm(9, 252) - .5), 1, 1, 1.02), bar), tint(.80 + .05 * fine, .98, 1, 1.03), ice * .75)
sheet = np.zeros((2048, 2048, 4), np.uint8); sheet[..., 3] = 255
for i, t in enumerate(T):
    t = np.clip(t, 0, 1); t = t if i == 12 and sys.argv[-1] != 'station' else t * (.5 / t.mean((0, 1)).mean())               # each one averages out to mid grey
    t = np.pad(t, ((PAD, PAD), (PAD, PAD), (0, 0)), 'wrap'); y, x = i // 4 * 512, i % 4 * 512; sheet[y:y + 512, x:x + 512, :3] = (np.clip(t, .02, .98) * 255 + .5).astype(np.uint8)
sheet[-8:, -8:, :3] = 128                                      # a spot with no material at all, for lamps and signs
open(sys.argv[1], 'wb').write(sheet.tobytes())
if len(sys.argv) > 2 and sys.argv[2] != 'station': from PIL import Image; Image.fromarray(sheet[..., :3]).save(sys.argv[2])
