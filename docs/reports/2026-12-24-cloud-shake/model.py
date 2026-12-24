"""The game's sums for a pixel's line of sight, done again outside it: once as the game does them
(numbers of 32 bits) and once with numbers twice as long, to see how far apart they land.

  model.py                 prints the table for the recording's camera
  model.py --glm-order     the same, with the matrix inverted sum for sum as glm does it
  import model             error_pixels(eye, quat, frame, ...) and swing(eye, ...) for other cameras

It follows src/scene/camera.cpp (view, projection), src/gfx/jitter.cpp (the fraction of a pixel a
frame is moved by) and shaders/clouds.slang (a point at depth 0.5 brought back from the screen,
less the eye). The game inverts the matrix with glm::inverse. `inverse` here works the same thing
out by cofactors in a plain order of its own, and the report's numbers are from it; `inverse_glm`
follows glm's order. The two round differently, by a few pixels (a swing of 8.9 against 12.5 for
the recording's camera). Neither is the game's answer to the last digit: a compiler may fuse a
multiply and an add, and the card rounds the shader's part its own way. What the model shows is
the size of the error, and that it is gone when no large number goes in.
"""
import numpy as np

F = np.float32
WIDE, HIGH, FOV, NEAR = 3840, 2160, 1.0471976, 0.1
EYE = (-267.23932, 5378.4863, -1684.3765)
QUAT = (0.13334562, -0.011853524, 0.98710626, 0.087747075)  # w x y z

def halton(i, base):
    f, r = 1.0, 0.0
    while i > 0:
        f /= base; r += f * (i % base); i //= base
    return r

def jitter(frame, cycle=8):
    i = frame % cycle + 1
    return halton(i, 2) - 0.5, halton(i, 3) - 0.5

def rotation(q, t):
    w, x, y, z = (t(v) for v in q)
    one, two = t(1), t(2)
    return np.array([[one - two * (y * y + z * z), two * (x * y - w * z), two * (x * z + w * y)],
                     [two * (x * y + w * z), one - two * (x * x + z * z), two * (y * z - w * x)],
                     [two * (x * z - w * y), two * (y * z + w * x), one - two * (x * x + y * y)]], dtype=t)

def matmul(a, b, t):
    out = np.zeros((4, 4), dtype=t)
    for r in range(4):
        for c in range(4):
            s = t(0)
            for k in range(4):
                s = t(s + t(a[r, k] * b[k, c]))
            out[r, c] = s
    return out

def view_projection(eye, quat, spot, t):
    rot = rotation(quat, t).T                      # the conjugate's matrix
    e = np.array(eye, dtype=t)
    view = np.eye(4, dtype=t)
    view[:3, :3] = rot
    for r in range(3):
        s = t(0)
        for k in range(3):
            s = t(s + t(rot[r, k] * t(-e[k])))
        view[r, 3] = s
    scale = t(1.0 / np.tan(FOV / 2))
    proj = np.zeros((4, 4), dtype=t)
    proj[0, 0] = t(scale / t(WIDE / HIGH)); proj[1, 1] = -scale; proj[2, 3] = t(NEAR); proj[3, 2] = t(-1)
    vp = matmul(proj, view, t)
    move = np.eye(4, dtype=t)
    move[0, 3] = t(2 * spot[0] / WIDE); move[1, 3] = t(2 * spot[1] / HIGH)
    return matmul(move, vp, t)

def inverse(m, t):
    """By cofactors, every sum in numbers of type t. Not in glm's order: see inverse_glm."""
    out = np.zeros((4, 4), dtype=t)
    def det3(a):
        return t(t(a[0, 0] * t(t(a[1, 1] * a[2, 2]) - t(a[1, 2] * a[2, 1]))) -
                 t(a[0, 1] * t(t(a[1, 0] * a[2, 2]) - t(a[1, 2] * a[2, 0]))) +
                 t(a[0, 2] * t(t(a[1, 0] * a[2, 1]) - t(a[1, 1] * a[2, 0]))))
    for r in range(4):
        for c in range(4):
            minor = np.delete(np.delete(m, r, 0), c, 1)
            out[c, r] = t((-1) ** (r + c)) * det3(minor)
    det = t(0)
    for c in range(4):
        det = t(det + t(m[0, c] * out[c, 0]))
    return (out / det).astype(t)

def inverse_glm(M, t):
    """glm::inverse for a 4 by 4 (glm/detail/func_matrix.inl), sum for sum: eighteen 2 by 2
    pieces shared between the sixteen answers, then times one over the determinant. glm keeps a
    matrix by columns, so its m[c][r] is M[r, c] here."""
    m = lambda c, r: t(M[r, c])
    piece = lambda a, b, c, d: t(t(a * b) - t(c * d))
    c00 = piece(m(2, 2), m(3, 3), m(3, 2), m(2, 3)); c02 = piece(m(1, 2), m(3, 3), m(3, 2), m(1, 3)); c03 = piece(m(1, 2), m(2, 3), m(2, 2), m(1, 3))
    c04 = piece(m(2, 1), m(3, 3), m(3, 1), m(2, 3)); c06 = piece(m(1, 1), m(3, 3), m(3, 1), m(1, 3)); c07 = piece(m(1, 1), m(2, 3), m(2, 1), m(1, 3))
    c08 = piece(m(2, 1), m(3, 2), m(3, 1), m(2, 2)); c10 = piece(m(1, 1), m(3, 2), m(3, 1), m(1, 2)); c11 = piece(m(1, 1), m(2, 2), m(2, 1), m(1, 2))
    c12 = piece(m(2, 0), m(3, 3), m(3, 0), m(2, 3)); c14 = piece(m(1, 0), m(3, 3), m(3, 0), m(1, 3)); c15 = piece(m(1, 0), m(2, 3), m(2, 0), m(1, 3))
    c16 = piece(m(2, 0), m(3, 2), m(3, 0), m(2, 2)); c18 = piece(m(1, 0), m(3, 2), m(3, 0), m(1, 2)); c19 = piece(m(1, 0), m(2, 2), m(2, 0), m(1, 2))
    c20 = piece(m(2, 0), m(3, 1), m(3, 0), m(2, 1)); c22 = piece(m(1, 0), m(3, 1), m(3, 0), m(1, 1)); c23 = piece(m(1, 0), m(2, 1), m(2, 0), m(1, 1))
    four = lambda *a: np.array(a, dtype=t)
    f0, f1, f2 = four(c00, c00, c02, c03), four(c04, c04, c06, c07), four(c08, c08, c10, c11)
    f3, f4, f5 = four(c12, c12, c14, c15), four(c16, c16, c18, c19), four(c20, c20, c22, c23)
    v0 = four(m(1, 0), m(0, 0), m(0, 0), m(0, 0)); v1 = four(m(1, 1), m(0, 1), m(0, 1), m(0, 1))
    v2 = four(m(1, 2), m(0, 2), m(0, 2), m(0, 2)); v3 = four(m(1, 3), m(0, 3), m(0, 3), m(0, 3))
    three = lambda a, fa, b, fb, c, fc: (((a * fa).astype(t) - (b * fb).astype(t)).astype(t) + (c * fc).astype(t)).astype(t)
    plus, minus = four(1, -1, 1, -1), four(-1, 1, -1, 1)
    columns = [three(v1, f0, v2, f1, v3, f2) * plus, three(v0, f0, v2, f3, v3, f4) * minus,
               three(v0, f1, v1, f3, v3, f5) * plus, three(v0, f2, v1, f4, v2, f5) * minus]
    dot = (four(m(0, 0), m(0, 1), m(0, 2), m(0, 3)) * four(*(column[0] for column in columns))).astype(t)
    one_over = t(t(1) / t(t(dot[0] + dot[1]) + t(dot[2] + dot[3])))
    out = np.zeros((4, 4), dtype=t)
    for c in range(4):
        out[:, c] = (columns[c] * one_over).astype(t)
    return out

def sight(inv, eye, sx, sy, depth, t):
    """shaders/clouds.slang: the point at `depth` on the pixel's line, less the eye, made one long."""
    sx = sx.astype(t); sy = sy.astype(t)
    p = [t(inv[r, 0]) * sx + t(inv[r, 1]) * sy + t(inv[r, 2] * t(depth)) + t(inv[r, 3]) for r in range(4)]
    e = np.array(eye, dtype=t)
    d = np.stack([(p[k] / p[3]).astype(t) - e[k] for k in range(3)], axis=-1).astype(t)
    return d / np.linalg.norm(d.astype(np.float64), axis=-1, keepdims=True)

def error_pixels(eye=EYE, quat=QUAT, frame=0, depth=0.5, rows=None, cols=None, cycle=8, smooth=True):
    """Where each pixel's line of sight, as the game works it out, really points: how many pixels
    across and down from the pixel itself. Returns (across, down) arrays, rows by cols."""
    spot = jitter(frame, cycle) if smooth else (0.0, 0.0)
    rows = np.arange(0, HIGH, 8) if rows is None else rows
    cols = np.arange(0, WIDE, 16) if cols is None else cols
    px, py = np.meshgrid(cols + 0.5, rows + 0.5)
    sx = px / WIDE * 2 - 1; sy = py / HIGH * 2 - 1
    inv = inverse(view_projection(eye, quat, spot, F), F)
    d = sight(inv, eye, sx, sy, depth, F).astype(np.float64)
    true = view_projection(eye, quat, spot, np.float64)
    far = np.array(eye, dtype=np.float64) + d * 20000.0
    clip = [true[r, 0] * far[..., 0] + true[r, 1] * far[..., 1] + true[r, 2] * far[..., 2] + true[r, 3] for r in range(4)]
    ax = (clip[0] / clip[3] + 1) / 2 * WIDE - px
    ay = (clip[1] / clip[3] + 1) / 2 * HIGH - py
    return ax, ay

if __name__ == '__main__':
    import sys
    if '--glm-order' in sys.argv:
        inverse = inverse_glm
    print('frame  moved by (px)     whole picture off by (px, mean)   scatter pixel to pixel (px, s.d.)')
    for f in range(8):
        ax, ay = error_pixels(frame=f)
        s = jitter(f)
        print(f'{f}      {s[0]:+.3f} {s[1]:+.3f}     across {ax.mean():+7.2f}  down {ay.mean():+7.2f}        across {ax.std():.2f}  down {ay.std():.2f}')
    ax, ay = error_pixels(smooth=False)
    print(f'none   +0.000 +0.000     across {ax.mean():+7.2f}  down {ay.mean():+7.2f}        across {ax.std():.2f}  down {ay.std():.2f}')


def swing(eye=EYE, quat=QUAT, depth=0.5, way='game', cycle=8):
    """Over the frames of one cycle: how far the whole picture's error swings (most less least of
    the mean, pixels down), the largest mean error, and the scatter from pixel to pixel.
    way: 'game' as the shaders do it; 'turn' with the eye left out of the matrix (the cure)."""
    means, scatters = [], []
    for f in range(cycle):
        if way == 'turn':
            ax, ay = error_turn(quat, f, cycle)
        else:
            ax, ay = error_pixels(eye, quat, f, depth, cycle=cycle)
        means.append(ay.mean()); scatters.append(np.hypot(ax - ax.mean(), ay - ay.mean()).mean())
    return max(means) - min(means), max(abs(m) for m in means), float(np.mean(scatters))

def error_turn(quat=QUAT, frame=0, cycle=8):
    """The cure: the matrix is made for a camera standing at the world's middle, so no large
    number is in it, and what comes back from the screen is the direction itself."""
    spot = jitter(frame, cycle)
    rows = np.arange(0, HIGH, 8); cols = np.arange(0, WIDE, 16)
    px, py = np.meshgrid(cols + 0.5, rows + 0.5)
    sx = px / WIDE * 2 - 1; sy = py / HIGH * 2 - 1
    zero = (0.0, 0.0, 0.0)
    inv = inverse(view_projection(zero, quat, spot, F), F)
    d = sight(inv, zero, sx, sy, 0.5, F).astype(np.float64)
    true = view_projection(zero, quat, spot, np.float64)
    far = d * 20000.0
    clip = [true[r, 0] * far[..., 0] + true[r, 1] * far[..., 1] + true[r, 2] * far[..., 2] + true[r, 3] for r in range(4)]
    return (clip[0] / clip[3] + 1) / 2 * WIDE - px, (clip[1] / clip[3] + 1) / 2 * HIGH - py
