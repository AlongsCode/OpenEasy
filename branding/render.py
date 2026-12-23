"""Generate canonical EasyMaxCore (易码灵枢) brand SVGs, mark.png, and multi-size app.ico.

Run directly from repository root:
    python branding/render.py

Requires Python Pillow (PIL) and Microsoft Edge (or Chromium/Chrome) for W3C SVG rasterization.
"""
from __future__ import annotations

import io
import math
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path
from PIL import Image

BRANDING_DIR = Path(__file__).resolve().parent
ICO_SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)

# Official C3-symmetric (120-degree rotational) geometry parameters for the EasyMaxCore jade prism mark.
# Tuned for optical harmony across full-color prism, pure 1-bit silhouette, and pure single-line wireframe.
CX = 128.0
CY = 156.0
RADIUS = 123.0
T_RIGHT_EDGE = 0.505
T_LEFT_STRAIGHT = 0.325
A1_NX = 0.295
A1_NY = -0.175
ARCH_LIFT = 0.088
ARCH_LIFT2_MULT = 1.12
SHOULDER_DROP = 0.205
L_C2_DX = -0.072
L_C2_DY = -0.155
APEX_FILLET = 4.5
B0_FILLET = 2.4
A0_FILLET = 2.2
INNER_APEX_NY = -0.505
SHADOW_SPLIT_T = 0.77

# Official Jade Prism Refraction palettes (top 0 deg, bottom-right 120 deg, bottom-left 240 deg)
# Ultra-restrained same-family emerald optical dispersion evoking "EasyLens" prism refraction.
PALETTE_LIGHT = (
    ("#0F7453", "#08523A", "#043B29", "#074D36"),  # Top: Imperial Jade
    ("#0B735E", "#075044", "#033931", "#064A3F"),  # Bottom-Right: Deep Teal-Jade
    ("#167D4E", "#0B5936", "#053F25", "#095130"),  # Bottom-Left: Forest Viridian
)
PALETTE_DARK = (
    ("#26D096", "#118F65", "#085B40", "#0C7654"),  # Top: Luminous Emerald
    ("#1BCFA8", "#0E8E76", "#07594B", "#0B7361"),  # Bottom-Right: Prism Aqua-Jade
    ("#36D68A", "#159557", "#0A5D36", "#0F7946"),  # Bottom-Left: Spring Jade
)


def _lerp(a: tuple[float, float], b: tuple[float, float], t: float) -> tuple[float, float]:
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)


def _add(a: tuple[float, float], b: tuple[float, float]) -> tuple[float, float]:
    return (a[0] + b[0], a[1] + b[1])


def _sub(a: tuple[float, float], b: tuple[float, float]) -> tuple[float, float]:
    return (a[0] - b[0], a[1] - b[1])


def _mul(a: tuple[float, float], s: float) -> tuple[float, float]:
    return (a[0] * s, a[1] * s)


def _eval_cubic_deriv(
    p0: tuple[float, float],
    p1: tuple[float, float],
    p2: tuple[float, float],
    p3: tuple[float, float],
    t: float,
) -> tuple[float, float]:
    u = 1.0 - t
    return (
        3.0 * u * u * (p1[0] - p0[0]) + 6.0 * u * t * (p2[0] - p1[0]) + 3.0 * t * t * (p3[0] - p2[0]),
        3.0 * u * u * (p1[1] - p0[1]) + 6.0 * u * t * (p2[1] - p1[1]) + 3.0 * t * t * (p3[1] - p2[1]),
    )


def _split_cubic_start(p0, p1, p2, p3, t: float):
    """Return sub-cubic on [t, 1]."""
    q01 = _lerp(p0, p1, t)
    q12 = _lerp(p1, p2, t)
    q23 = _lerp(p2, p3, t)
    q012 = _lerp(q01, q12, t)
    q123 = _lerp(q12, q23, t)
    pt = _lerp(q012, q123, t)
    return pt, q123, q23, p3


def _split_cubic_end(p0, p1, p2, p3, t: float):
    """Return sub-cubic on [0, t]."""
    q01 = _lerp(p0, p1, t)
    q12 = _lerp(p1, p2, t)
    q23 = _lerp(p2, p3, t)
    q012 = _lerp(q01, q12, t)
    q123 = _lerp(q12, q23, t)
    pt = _lerp(q012, q123, t)
    return p0, q01, q012, pt


def compute_blade_geometry(cx: float = CX, cy: float = CY, radius: float = RADIUS) -> dict[str, object]:
    """Return exact SVG path strings (outer_d, shadow_d, ridge_d) and key reference geometry for the top blade."""
    def p(nx: float, ny: float) -> tuple[float, float]:
        return (cx + nx * radius, cy + ny * radius)

    s3_2 = math.sqrt(3.0) / 2.0
    v0_n = (0.0, -1.0)
    v1_n = (s3_2, 0.5)
    v2_n = (-s3_2, 0.5)

    b0_n = _lerp(v0_n, v1_n, T_RIGHT_EDGE)
    pl_n = _lerp(v0_n, v2_n, T_LEFT_STRAIGHT)

    a240 = math.radians(240.0)
    a0_n = (
        A1_NX * math.cos(a240) - A1_NY * math.sin(a240),
        A1_NX * math.sin(a240) + A1_NY * math.cos(a240),
    )

    u_left = (-0.5, s3_2)
    u_right = (0.5, s3_2)
    l_c1_n = (pl_n[0] + u_left[0] * SHOULDER_DROP, pl_n[1] + u_left[1] * SHOULDER_DROP)
    l_c2_n = (a0_n[0] + L_C2_DX, a0_n[1] + L_C2_DY)

    dx, dy = b0_n[0] - a0_n[0], b0_n[1] - a0_n[1]
    ln = math.hypot(dx, dy)
    nx_u, ny_u = dy / ln, -dx / ln
    i_c1_n = (a0_n[0] + dx * 0.34 + nx_u * ARCH_LIFT, a0_n[1] + dy * 0.34 + ny_u * ARCH_LIFT)
    i_c2_n = (
        a0_n[0] + dx * 0.70 + nx_u * ARCH_LIFT * ARCH_LIFT2_MULT,
        a0_n[1] + dy * 0.70 + ny_u * ARCH_LIFT * ARCH_LIFT2_MULT,
    )

    v0, v1, v2 = p(*v0_n), p(*v1_n), p(*v2_n)
    b0, pl, a0 = p(*b0_n), p(*pl_n), p(*a0_n)
    a1 = p(A1_NX, A1_NY)
    l_c1, l_c2 = p(*l_c1_n), p(*l_c2_n)
    i_c1, i_c2 = p(*i_c1_n), p(*i_c2_n)

    # 1. Optical micro-fillet at outer apex v0 (keeps crisp prism look + razor clean 16px & monoline)
    v0_l = _add(v0, _mul(u_left, APEX_FILLET))
    v0_r = _add(v0, _mul(u_right, APEX_FILLET))
    start_seg = f"M{v0_l[0]:.2f} {v0_l[1]:.2f}Q{v0[0]:.2f} {v0[1]:.2f} {v0_r[0]:.2f} {v0_r[1]:.2f}"

    # 2. Subtle precision smoothing at outer-right corner b0
    ar_p0, ar_p1, ar_p2, ar_p3 = b0, i_c2, i_c1, a0
    b0_in = _sub(b0, _mul(u_right, B0_FILLET))
    d0 = math.hypot(*_eval_cubic_deriv(ar_p0, ar_p1, ar_p2, ar_p3, 0.0))
    t_b = min(0.08, B0_FILLET / max(d0, 1.0))
    ar_p0, ar_p1, ar_p2, ar_p3 = _split_cubic_start(ar_p0, ar_p1, ar_p2, ar_p3, t_b)
    b0_seg = f"L{b0_in[0]:.2f} {b0_in[1]:.2f}Q{b0[0]:.2f} {b0[1]:.2f} {ar_p0[0]:.2f} {ar_p0[1]:.2f}"

    # 3. Subtle precision smoothing at inner aperture corner a0
    sh_p0, sh_p1, sh_p2, sh_p3 = a0, l_c2, l_c1, pl
    da_end = math.hypot(*_eval_cubic_deriv(ar_p0, ar_p1, ar_p2, ar_p3, 1.0))
    t_ae = 1.0 - min(0.08, A0_FILLET / max(da_end, 1.0))
    ar_p0, ar_p1, ar_p2, ar_p3 = _split_cubic_end(ar_p0, ar_p1, ar_p2, ar_p3, t_ae)

    ds0 = math.hypot(*_eval_cubic_deriv(sh_p0, sh_p1, sh_p2, sh_p3, 0.0))
    t_s0 = min(0.09, A0_FILLET / max(ds0, 1.0))
    sh_p0, sh_p1, sh_p2, sh_p3 = _split_cubic_start(sh_p0, sh_p1, sh_p2, sh_p3, t_s0)

    mid_seg = (
        f"C{ar_p1[0]:.2f} {ar_p1[1]:.2f} {ar_p2[0]:.2f} {ar_p2[1]:.2f} {ar_p3[0]:.2f} {ar_p3[1]:.2f}"
        f"Q{a0[0]:.2f} {a0[1]:.2f} {sh_p0[0]:.2f} {sh_p0[1]:.2f}"
        f"C{sh_p1[0]:.2f} {sh_p1[1]:.2f} {sh_p2[0]:.2f} {sh_p2[1]:.2f} {sh_p3[0]:.2f} {sh_p3[1]:.2f}"
    )

    outer_d = f"{start_seg}{b0_seg}{mid_seg}Z"

    # Recessed prism shadow facet & interior ridge line aligned seamlessly with the trimmed inner arch
    k0 = p(0.0, INNER_APEX_NY)
    sp0, sp1, sp2, m0 = _split_cubic_end(ar_p3, ar_p2, ar_p1, ar_p0, SHADOW_SPLIT_T)
    shadow_d = (
        f"M{k0[0]:.2f} {k0[1]:.2f}"
        f"L{m0[0]:.2f} {m0[1]:.2f}"
        f"C{sp2[0]:.2f} {sp2[1]:.2f} {sp1[0]:.2f} {sp1[1]:.2f} {sp0[0]:.2f} {sp0[1]:.2f}Z"
    )
    ridge_d = f"M{sp0[0]:.2f} {sp0[1]:.2f}L{k0[0]:.2f} {k0[1]:.2f}L{m0[0]:.2f} {m0[1]:.2f}"

    return {
        "outer_d": outer_d,
        "shadow_d": shadow_d,
        "ridge_d": ridge_d,
        "v0": v0,
        "v1": v1,
        "v2": v2,
        "core_r": math.hypot(a1[0] - cx, a1[1] - cy),
    }


def _prism_defs(palette: tuple[tuple[str, str, str, str], ...], prefix: str, indent: str = "    ") -> str:
    lines: list[str] = []
    for idx, (c1, c2, s1, s2) in enumerate(palette):
        lines.append(
            f'{indent}<linearGradient id="{prefix}-j{idx}" x1="15%" y1="0%" x2="85%" y2="100%">\n'
            f'{indent}  <stop offset="0%" stop-color="{c1}"/>\n'
            f'{indent}  <stop offset="100%" stop-color="{c2}"/>\n'
            f'{indent}</linearGradient>'
        )
        lines.append(
            f'{indent}<linearGradient id="{prefix}-s{idx}" x1="50%" y1="0%" x2="50%" y2="100%">\n'
            f'{indent}  <stop offset="0%" stop-color="{s1}"/>\n'
            f'{indent}  <stop offset="100%" stop-color="{s2}"/>\n'
            f'{indent}</linearGradient>'
        )
    return "\n".join(lines)


def _prism_blades(outer_d: str, shadow_d: str, prefix: str, indent: str = "  ") -> str:
    """Emit 3 inline C3-rotated blade groups (pure SVG 1.1 & SVG 2, zero <use> compatibility issues)."""
    lines: list[str] = []
    for idx, deg in enumerate((0, 120, 240)):
        open_tag = f'{indent}<g>' if deg == 0 else f'{indent}<g transform="rotate({deg} {CX:.0f} {CY:.0f})">'
        lines.append(open_tag)
        lines.append(f'{indent}  <path d="{outer_d}" fill="url(#{prefix}-j{idx})"/>')
        lines.append(f'{indent}  <path d="{shadow_d}" fill="url(#{prefix}-s{idx})"/>')
        lines.append(f'{indent}</g>')
    return "\n".join(lines)


def _mono_blades(outer_d: str, indent: str = "  ") -> str:
    """Pure 1-bit flat monochrome blades (fill='currentColor', zero shadows)."""
    lines: list[str] = []
    for deg in (0, 120, 240):
        open_tag = f'{indent}<g>' if deg == 0 else f'{indent}<g transform="rotate({deg} {CX:.0f} {CY:.0f})">'
        lines.append(f'{open_tag}<path d="{outer_d}" fill="currentColor"/></g>')
    return "\n".join(lines)


def _line_blades(outer_d: str, ridge_d: str | None = None, stroke_w: float = 4.6, indent: str = "  ") -> str:
    """Pure single-line wireframe blades (stroke='currentColor', zero fills)."""
    lines: list[str] = []
    for deg in (0, 120, 240):
        open_tag = f'{indent}<g>' if deg == 0 else f'{indent}<g transform="rotate({deg} {CX:.0f} {CY:.0f})">'
        lines.append(open_tag)
        lines.append(
            f'{indent}  <path d="{outer_d}" stroke="currentColor" stroke-width="{stroke_w:.1f}" '
            f'stroke-linejoin="round" stroke-linecap="round"/>'
        )
        if ridge_d is not None:
            lines.append(
                f'{indent}  <path d="{ridge_d}" stroke="currentColor" stroke-width="2.1" '
                f'stroke-opacity="0.48" stroke-linejoin="round" stroke-linecap="round"/>'
            )
        lines.append(f'{indent}</g>')
    return "\n".join(lines)


def _build_construction_svg(geom: dict[str, object]) -> str:
    """Build the 4-step geometric construction & brand concept breakdown SVG."""
    outer_d = str(geom["outer_d"])
    shadow_d = str(geom["shadow_d"])
    ridge_d = str(geom["ridge_d"])
    v0, v1, v2 = geom["v0"], geom["v1"], geom["v2"]
    core_r = float(geom["core_r"])

    def card_g(box_x: float, box_y: float, box_w: float, box_h: float, inner: str, s: float) -> str:
        tx = (box_x + box_w / 2.0) - CX * s
        ty = (box_y + box_h / 2.0 + 4.0) - CY * s
        return f'<g transform="translate({tx:.1f} {ty:.1f}) scale({s:.4f})">{inner}</g>'

    s1_inner = f'''
      <circle cx="{CX:.1f}" cy="{CY:.1f}" r="{RADIUS:.1f}" stroke="#CBD9D2" stroke-width="1.8" stroke-dasharray="6 5"/>
      <circle cx="{CX:.1f}" cy="{CY:.1f}" r="{core_r:.1f}" fill="#0E6B4C" fill-opacity="0.10" stroke="#0E6B4C" stroke-width="2.6" stroke-dasharray="5 4"/>
      <polygon points="{v0[0]:.1f},{v0[1]:.1f} {v1[0]:.1f},{v1[1]:.1f} {v2[0]:.1f},{v2[1]:.1f}" fill="#0E6B4C" fill-opacity="0.04" stroke="#0B2E22" stroke-width="3.4" stroke-linejoin="round"/>
      <line x1="{CX:.1f}" y1="{CY:.1f}" x2="{v0[0]:.1f}" y2="{v0[1]:.1f}" stroke="#149A6E" stroke-width="2.0" stroke-dasharray="4 4"/>
      <line x1="{CX:.1f}" y1="{CY:.1f}" x2="{v1[0]:.1f}" y2="{v1[1]:.1f}" stroke="#149A6E" stroke-width="2.0" stroke-dasharray="4 4"/>
      <line x1="{CX:.1f}" y1="{CY:.1f}" x2="{v2[0]:.1f}" y2="{v2[1]:.1f}" stroke="#149A6E" stroke-width="2.0" stroke-dasharray="4 4"/>
      <circle cx="{CX:.1f}" cy="{CY:.1f}" r="6.0" fill="#0E6B4C"/>
      <circle cx="{v0[0]:.1f}" cy="{v0[1]:.1f}" r="4.8" fill="#0B2E22"/>
      <circle cx="{v1[0]:.1f}" cy="{v1[1]:.1f}" r="4.8" fill="#0B2E22"/>
      <circle cx="{v2[0]:.1f}" cy="{v2[1]:.1f}" r="4.8" fill="#0B2E22"/>
    '''

    s2_blades = ""
    for deg in (0, 120, 240):
        tf = "" if deg == 0 else f' transform="rotate({deg} {CX:.0f} {CY:.0f})"'
        s2_blades += f'<g{tf}><path d="{outer_d}" fill="#0E6B4C" fill-opacity="0.14" stroke="#0E6B4C" stroke-width="2.8" stroke-linejoin="round"/></g>'
    s2_inner = f'''
      <circle cx="{CX:.1f}" cy="{CY:.1f}" r="{RADIUS:.1f}" stroke="#DCE6E1" stroke-width="1.6" stroke-dasharray="5 5"/>
      <circle cx="{CX:.1f}" cy="{CY:.1f}" r="{core_r:.1f}" stroke="#22C58B" stroke-width="2.2" stroke-dasharray="4 4"/>
      {s2_blades}
      <circle cx="{CX:.1f}" cy="{CY:.1f}" r="5.0" fill="#0E6B4C"/>
      <path d="M{CX-22:.1f} {CY-26:.1f} A34 34 0 0 1 {CX+22:.1f} {CY-26:.1f}" stroke="#0B2E22" stroke-width="2.4" fill="none"/>
      <polygon points="{CX+26:.1f},{CY-23:.1f} {CX+16:.1f},{CY-31:.1f} {CX+19:.1f},{CY-19:.1f}" fill="#0B2E22"/>
    '''

    s3_blades = ""
    for deg in (0, 120, 240):
        tf = "" if deg == 0 else f' transform="rotate({deg} {CX:.0f} {CY:.0f})"'
        s3_blades += (
            f'<g{tf}>'
            f'<path d="{outer_d}" stroke="#0B2E22" stroke-width="5.0" stroke-linejoin="round" stroke-linecap="round"/>'
            f'<path d="{ridge_d}" stroke="#0E6B4C" stroke-width="2.2" stroke-linejoin="round" stroke-linecap="round" stroke-opacity="0.55"/>'
            f'</g>'
        )

    s4_blades = _prism_blades(outer_d, shadow_d, "oe-c", indent="")
    steps_meta = [
        ("01", "正三角棱镜 × 中心灵枢", "正三角呼应「易镜」光学三棱镜与稳固内核，\n中心圆定出负空间光圈（Aperture）"),
        ("02", "C3 120° 旋切 × 一核三支", "三片流线棱翼等宽旋合，留白出弧边「灵枢」\n核心，折射三端平台 / 三大架构支柱"),
        ("03", "纯单线条骨架（零填充）", "剥离色彩与阴影后，微倒角外棱与顺滑内弧\n依然保持建筑级单线优雅，适合线标/动效"),
        ("04", "灵枢碧玉 · 棱镜折射成品", "东方翡翠配克制双折面光影，三翼同源\n微折射赋予「易镜」专属光学辨识度"),
    ]
    inners = [s1_inner, s2_inner, s3_blades, s4_blades]

    cards = []
    for idx in range(4):
        x = 36 + idx * 348
        y = 104
        cw, ch = 324, 392
        num, title, desc = steps_meta[idx]
        d_lines = desc.split("\n")
        bx, by, bw, bh = x + 24, y + 52, 276, 228
        s_val = 0.72 if idx < 2 else 0.80
        cards.append(f'''
          <rect x="{x}" y="{y}" width="{cw}" height="{ch}" rx="16" fill="#FFFFFF" stroke="#DCE5E0" stroke-width="1.5"/>
          <rect x="{x+18}" y="{y+16}" width="40" height="24" rx="12" fill="#E8F4EE"/>
          <text x="{x+38}" y="{y+33}" text-anchor="middle" fill="#0E6B4C" font-family="'Segoe UI',Arial,sans-serif" font-size="13" font-weight="700">{num}</text>
          <rect x="{bx}" y="{by}" width="{bw}" height="{bh}" rx="12" fill="#F8FAF9" stroke="#E7EFEA" stroke-width="1"/>
          {card_g(bx, by, bw, bh, inners[idx], s_val)}
          <text x="{x+24}" y="{y+312}" fill="#0B2E22" font-family="'PingFang SC','Microsoft YaHei UI',sans-serif" font-size="18" font-weight="700">{title}</text>
          <text x="{x+24}" y="{y+340}" fill="#4F695E" font-family="'PingFang SC','Microsoft YaHei UI',sans-serif" font-size="13">{d_lines[0]}</text>
          <text x="{x+24}" y="{y+360}" fill="#4F695E" font-family="'PingFang SC','Microsoft YaHei UI',sans-serif" font-size="13">{d_lines[1]}</text>
        ''')
        if idx < 3:
            ax, ay = x + cw + 4, y + 166
            cards.append(
                f'<path d="M{ax} {ay} L{ax+14} {ay} M{ax+9} {ay-5} L{ax+15} {ay} L{ax+9} {ay+5}" '
                f'stroke="#94B5A7" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" fill="none"/>'
            )

    return f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="1440" height="528" viewBox="0 0 1440 528" fill="none">
  <title>易码灵枢 EasyMaxCore 标志设计构思与几何演进</title>
  <defs>
{_prism_defs(PALETTE_LIGHT, "oe-c", indent="    ")}
  </defs>
  <rect width="1440" height="528" fill="#F3F7F5"/>
  <rect width="1440" height="76" fill="#0B2E22"/>
  <text x="36" y="38" fill="#F2FBF7" font-family="'PingFang SC','Microsoft YaHei UI',sans-serif" font-size="24" font-weight="700">易码灵枢（EasyMaxCore）· 标志设计构思与几何演进</text>
  <text x="36" y="60" fill="#8CC5AE" font-family="'Segoe UI','Microsoft YaHei UI',sans-serif" font-size="13">一形多意：负空间「灵枢」光圈核心 × C3 120° 流线棱镜三支 × 纯单线条精密几何</text>
  {"".join(cards)}
</svg>
'''


def write_canonical_svgs() -> None:
    geom = compute_blade_geometry()
    outer_d = str(geom["outer_d"])
    shadow_d = str(geom["shadow_d"])
    ridge_d = str(geom["ridge_d"])

    # 1. Primary transparent full-color mark (light / neutral backgrounds, subtle 3-wing jade prism refraction)
    mark_svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256" fill="none">
  <title>易码灵枢 EasyMaxCore</title>
  <defs>
{_prism_defs(PALETTE_LIGHT, "oe-l")}
  </defs>
{_prism_blades(outer_d, shadow_d, "oe-l", indent="  ")}
</svg>
'''

    # 2. Dark-surface luminous jade prism mark (dark IDE title bars / dark theme docs)
    mark_dark_svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256" fill="none">
  <title>易码灵枢 EasyMaxCore (Dark)</title>
  <defs>
{_prism_defs(PALETTE_DARK, "oe-d")}
  </defs>
{_prism_blades(outer_d, shadow_d, "oe-d", indent="  ")}
</svg>
'''

    # 3. Pure 1-bit monochrome silhouette mark (fill="currentColor", zero gradients/shadows)
    mark_mono_svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256" fill="none">
  <title>易码灵枢 EasyMaxCore (Monochrome)</title>
{_mono_blades(outer_d, indent="  ")}
</svg>
'''

    # 4. Pure single-line monoline wireframe mark (stroke="currentColor", ultra-clean for engraving/loading animation)
    mark_line_svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256" fill="none">
  <title>易码灵枢 EasyMaxCore (Monoline)</title>
{_line_blades(outer_d, ridge_d=None, stroke_w=4.6, indent="  ")}
</svg>
'''

    # 5. Architectural monoline mark with subtle inner prism facet ridge (stroke="currentColor")
    mark_line_prism_svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256" fill="none">
  <title>易码灵枢 EasyMaxCore (Prism Monoline)</title>
{_line_blades(outer_d, ridge_d=ridge_d, stroke_w=4.6, indent="  ")}
</svg>
'''

    # 6. Application icon badge (white squircle + subtle hairline rim + optically centered prism mark)
    app_icon_svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256" fill="none">
  <title>易码灵枢 EasyMaxCore App Icon</title>
  <defs>
    <linearGradient id="oe-bg" x1="0%" y1="0%" x2="0%" y2="100%">
      <stop offset="0%" stop-color="#FFFFFF"/>
      <stop offset="100%" stop-color="#F6FAF8"/>
    </linearGradient>
{_prism_defs(PALETTE_LIGHT, "oe-i")}
  </defs>
  <rect x="2" y="2" width="252" height="252" rx="56" fill="url(#oe-bg)" stroke="#0A543B" stroke-opacity="0.10" stroke-width="2"/>
  <g transform="translate(128 128) scale(0.86) translate(-128 -128)">
{_prism_blades(outer_d, shadow_d, "oe-i", indent="    ")}
  </g>
</svg>
'''

    # 7. Horizontal lockup (light surface) — balanced 3:1 ratio
    logo_horiz_svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="396" height="132" viewBox="0 0 396 132" fill="none">
  <title>易码灵枢 EasyMaxCore</title>
  <defs>
{_prism_defs(PALETTE_LIGHT, "oe-hl")}
  </defs>
  <g transform="translate(14 10) scale(0.44)">
{_prism_blades(outer_d, shadow_d, "oe-hl", indent="    ")}
  </g>
  <text x="144" y="68" fill="#0B2E22" font-family="'PingFang SC','Microsoft YaHei UI','Noto Sans CJK SC',sans-serif" font-size="48" font-weight="700" letter-spacing="4">易码灵枢</text>
  <text x="147" y="102" fill="#0E6B4C" font-family="'Segoe UI','Inter','Helvetica Neue',Arial,sans-serif" font-size="20" font-weight="600" letter-spacing="4.6">EASYMAXCORE</text>
</svg>
'''

    # 8. Horizontal lockup (dark surface) — balanced 3:1 ratio
    logo_horiz_dark_svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="396" height="132" viewBox="0 0 396 132" fill="none">
  <title>易码灵枢 EasyMaxCore (Dark)</title>
  <defs>
{_prism_defs(PALETTE_DARK, "oe-hd")}
  </defs>
  <g transform="translate(14 10) scale(0.44)">
{_prism_blades(outer_d, shadow_d, "oe-hd", indent="    ")}
  </g>
  <text x="144" y="68" fill="#F2FBF7" font-family="'PingFang SC','Microsoft YaHei UI','Noto Sans CJK SC',sans-serif" font-size="48" font-weight="700" letter-spacing="4">易码灵枢</text>
  <text x="147" y="102" fill="#22C58B" font-family="'Segoe UI','Inter','Helvetica Neue',Arial,sans-serif" font-size="20" font-weight="600" letter-spacing="4.6">EASYMAXCORE</text>
</svg>
'''

    # 9. Brand geometric construction & concept story sheet
    construction_svg = _build_construction_svg(geom)

    files = {
        "mark.svg": mark_svg,
        "mark-dark.svg": mark_dark_svg,
        "mark-mono.svg": mark_mono_svg,
        "mark-line.svg": mark_line_svg,
        "mark-line-prism.svg": mark_line_prism_svg,
        "app-icon.svg": app_icon_svg,
        "logo-horizontal.svg": logo_horiz_svg,
        "logo-horizontal-dark.svg": logo_horiz_dark_svg,
        "construction.svg": construction_svg,
    }
    for name, content in files.items():
        (BRANDING_DIR / name).write_text(content, encoding="utf-8", newline="\n")


def find_browser() -> str:
    candidates = [
        r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
        r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
        r"C:\Program Files\Google\Chrome\Application\chrome.exe",
        shutil.which("msedge") or "",
        shutil.which("chromium") or "",
        shutil.which("google-chrome") or "",
    ]
    for c in candidates:
        if c and Path(c).is_file():
            return c
    raise RuntimeError("No Chromium/Edge executable found to rasterize branding SVGs")


def rasterize_svg(browser: str, svg_path: Path, width: int, height: int, out_png: Path) -> Image.Image:
    # Render at 2x supersampling then Lanczos downsample for ultra-crisp edges at all sizes.
    scale = 2 if max(width, height) <= 512 else 1
    rw, rh = width * scale, height * scale
    with tempfile.TemporaryDirectory(prefix="oe-brand-") as td:
        wrapper = Path(td) / "render.html"
        raw_png = Path(td) / "raw.png"
        svg_text = svg_path.read_text(encoding="utf-8")
        wrapper.write_text(
            f"<!doctype html><html><head><meta charset='utf-8'><style>"
            f"html,body{{margin:0;padding:0;width:{rw}px;height:{rh}px;overflow:hidden;background:transparent;}}"
            f"svg{{display:block;width:{rw}px;height:{rh}px;}}"
            f"</style></head><body>{svg_text}</body></html>",
            encoding="utf-8",
        )
        subprocess.run(
            [
                browser,
                "--headless",
                "--disable-gpu",
                "--hide-scrollbars",
                "--default-background-color=00000000",
                "--force-device-scale-factor=1",
                f"--window-size={rw},{rh}",
                f"--screenshot={raw_png}",
                "file:///" + str(wrapper).replace("\\", "/"),
            ],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        im = Image.open(raw_png).convert("RGBA")
        if im.size != (width, height):
            im = im.resize((width, height), Image.LANCZOS)
        im.save(out_png, format="PNG", optimize=True)
        return im


def write_png_ico(master_512: Image.Image, out_ico: Path) -> None:
    """Write a standard 32-bit RGBA PNG-in-ICO containing all 9 Windows Explorer/Taskbar sizes."""
    frames: list[tuple[int, bytes]] = []
    for sz in ICO_SIZES:
        resized = master_512.resize((sz, sz), Image.LANCZOS)
        buf = io.BytesIO()
        resized.save(buf, format="PNG", optimize=True)
        frames.append((sz, buf.getvalue()))

    header = struct.pack("<HHH", 0, 1, len(frames))
    directory = bytearray()
    offset = 6 + 16 * len(frames)
    for sz, blob in frames:
        dim = 0 if sz == 256 else sz
        directory += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(blob), offset)
        offset += len(blob)

    with out_ico.open("wb") as f:
        f.write(header)
        f.write(directory)
        for _, blob in frames:
            f.write(blob)


def main() -> None:
    write_canonical_svgs()
    browser = find_browser()

    # Render canonical transparent mark.png (256x256 RGBA)
    rasterize_svg(browser, BRANDING_DIR / "mark.svg", 256, 256, BRANDING_DIR / "mark.png")

    # Render 512x512 master of app-icon.svg, then encode all 9 sizes into app.ico
    with tempfile.TemporaryDirectory(prefix="oe-ico-") as td:
        master_png = Path(td) / "app-icon-512.png"
        master = rasterize_svg(browser, BRANDING_DIR / "app-icon.svg", 512, 512, master_png)
        write_png_ico(master, BRANDING_DIR / "app.ico")

    print("Generated 9 canonical SVGs, mark.png (256x256), and app.ico (9 sizes).")


if __name__ == "__main__":
    main()
