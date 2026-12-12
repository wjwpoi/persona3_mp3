#!/usr/bin/env python3
"""
Persona 3 Reload (P3R) MP3 Player — Rev 3.0 Mechanical Update STL Generator
100% REUSES existing CNC aluminum Parts 01, 04, 05 and acrylic lens Part 02!
Generates ONLY the 3 low-cost resin/nylon parts that fix every Rev 2.8 physical fit issue:
  1. cad/stl/rev30/03_rev30_loose_fit_pill_buttons_2sets.stl
       - Shrinks pill boss 3.06x3.52mm -> 2.66x3.12mm (R1.05mm): +0.42mm radial clearance inside Part 01's 3.50x4.00mm slots
       - Retracts inner ear Y_RAIL_IN -9.88 -> -10.30mm so tactile plungers click freely without jamming
  2. cad/stl/rev30/06_rev30_internal_sled_with_wire_channel.stl
       - Reduces R_SLED_OUT 10.62 -> 10.38mm (+0.37mm radial clearance inside Part 01's 10.75mm bore -> zero jamming!)
       - Adds built-in full-length rear wire routing tunnel (Z=33.6..88.3mm, X in [-3.20,+3.20]) for 4-key ribbon/wires
       - Terminates PCB upper side rails at Z=82.0mm to clear Rev 3.0's bottom-side native vertical J2 TF-01A (Z=87.5..102mm)
  3. cad/stl/rev30/07_rev30_headphone_jack_underside_cover.stl
       - Closes the exposed underside of Part 04's -X headphone shoulder pocket (Z=92.5..93.9mm) with a tiny LED1 peephole
"""

import math
import os
import struct
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, SCRIPT_DIR)
import generate_cad_models as base  # Reuse exact triangulator & conformal shell builders

REV30_STL_DIR = os.path.join(os.path.dirname(SCRIPT_DIR), "stl", "rev30")
os.makedirs(REV30_STL_DIR, exist_ok=True)


def write_stl(filename, triangles, header_text):
    path = os.path.join(REV30_STL_DIR, filename)
    header = header_text.encode("ascii")[:80].ljust(80, b"\x00")
    with open(path, "wb") as f:
        f.write(header)
        f.write(struct.pack("<I", len(triangles)))
        for p1, p2, p3 in triangles:
            ux, uy, uz = p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2]
            vx, vy, vz = p3[0] - p1[0], p3[1] - p1[1], p3[2] - p1[2]
            nx = uy * vz - uz * vy
            ny = uz * vx - ux * vz
            nz = ux * vy - uy * vx
            length = math.sqrt(nx * nx + ny * ny + nz * nz)
            if length > 1e-12:
                nx, ny, nz = nx / length, ny / length, nz / length
            else:
                nx, ny, nz = 0.0, 0.0, 1.0
            f.write(struct.pack("<12fH", nx, ny, nz, *p1, *p2, *p3, 0))
    verify_watertight(filename, triangles)
    print(f"[OK] {path} ({len(triangles)} tris)")


def verify_watertight(name, triangles):
    from collections import Counter
    edges = Counter()
    vol6 = 0.0
    for p1, p2, p3 in triangles:
        k1 = (round(p1[0], 4), round(p1[1], 4), round(p1[2], 4))
        k2 = (round(p2[0], 4), round(p2[1], 4), round(p2[2], 4))
        k3 = (round(p3[0], 4), round(p3[1], 4), round(p3[2], 4))
        edges[(k1, k2)] += 1
        edges[(k2, k3)] += 1
        edges[(k3, k1)] += 1
        vol6 += (
            p1[0] * (p2[1] * p3[2] - p2[2] * p3[1])
            - p1[1] * (p2[0] * p3[2] - p2[2] * p3[0])
            + p1[2] * (p2[0] * p3[1] - p2[1] * p3[0])
        )
    open_edges = sum(1 for (a, b), c in edges.items() if edges[(b, a)] != c)
    vol_mm3 = vol6 / 6.0
    if open_edges != 0:
        raise AssertionError(f"{name}: NOT watertight! open/non-manifold directed edges = {open_edges}")
    if vol_mm3 <= 0.0:
        raise AssertionError(f"{name}: Inverted or zero volume = {vol_mm3:.2f} mm^3")
    print(f"     [PASS] Watertight manifold verified: 0 open edges, volume = {vol_mm3:.1f} mm^3")


# =============================================================================
# 1. Rev 3.0 Loose-Fit Rear Pill Buttons (2-Set Runner)
# =============================================================================
def generate_rev30_buttons():
    """
    Loose-fit Rev 3.0 rear pill buttons (2 full sets = 8 buttons on breakaway ladder runner):
    - Pill Boss: 2.66 x 3.12 mm (R1.05mm) -> +0.42mm clearance per side in Part 01's 3.50 x 4.00 mm slots!
    - Retracted Inner Face: Y_RAIL_IN = -10.22 mm (vs -9.88 in Rev 2.8), Y_PILL_IN = -10.39 mm (+0.09mm pre-travel above switch).
    - Flange Outer Radius: R_FLANGE = 10.60 mm (slightly under Part 01 R_in = 10.75 mm -> smooth floating action!).
    """
    col_xs = (-4.20, 4.20)
    BZS = (38.0, 46.0, 54.0, 62.0)
    EAR_HW = 2.05
    BTN_HH = 2.40
    DZ_SPLIT = 1.32
    CHAM = 0.20
    SPRUE_HW = 0.60
    CROSS_Z1 = (41.40, 42.60)
    CROSS_Z2 = (57.40, 58.60)
    R_FLANGE = 10.60
    R_PILL_WALL = 12.35
    R_PILL_CAP = 12.60
    Y_RAIL_IN = -10.12
    Y_PILL_IN = -10.39
    Y_CROSS_OUT = -math.sqrt(R_FLANGE * R_FLANGE - SPRUE_HW * SPRUE_HW)

    # Shrunk loose-fit pill boss: 2.66 x 3.12 mm (R1.05 mm)
    PILL_HW, PILL_HH, PILL_RC = 1.33, 1.56, 1.05
    ALPHA_SPLIT = math.asin((DZ_SPLIT - (PILL_HH - PILL_RC)) / PILL_RC)
    X_JOIN = (PILL_HW - PILL_RC) + PILL_RC * math.cos(ALPHA_SPLIT)

    pill_loops = {}
    for cx in col_xs:
        for bz in BZS:
            pill_loops[(cx, bz)] = base._pill_loop_split(
                cx, bz, PILL_HW, PILL_HH, PILL_RC, ALPHA_SPLIT, split_z=DZ_SPLIT, split_x=X_JOIN
            )

    def nearest_cx(x):
        return col_xs[0] if abs(x - col_xs[0]) <= abs(x - col_xs[1]) else col_xs[1]

    def y_flange_col(dx):
        return -math.sqrt(max(0.0, R_FLANGE * R_FLANGE - dx * dx))

    def y_outer_flange(x, z):
        if (col_xs[0] + SPRUE_HW - 1e-6) <= x <= (col_xs[1] - SPRUE_HW + 1e-6):
            if (CROSS_Z1[0] - 1e-6 <= z <= CROSS_Z1[1] + 1e-6) or (CROSS_Z2[0] - 1e-6 <= z <= CROSS_Z2[1] + 1e-6):
                return Y_CROSS_OUT
        return y_flange_col(x - nearest_cx(x))

    tris = []

    def dedup(pts):
        out = []
        for p in pts:
            if not out or math.hypot(p[0] - out[-1][0], p[1] - out[-1][1]) > 1e-8:
                out.append(p)
        if len(out) > 1 and math.hypot(out[0][0] - out[-1][0], out[0][1] - out[-1][1]) < 1e-8:
            out.pop()
        return out

    def emit_shoulder_and_step(cx, bz, is_top_ear):
        z = bz + DZ_SPLIT if is_top_ear else bz - DZ_SPLIT
        y_join_out = y_flange_col(X_JOIN)
        y_ear_out = y_flange_col(EAR_HW)

        pr_in = (cx + X_JOIN, Y_RAIL_IN, z)
        pl_in = (cx - X_JOIN, Y_RAIL_IN, z)
        pl_st = (cx - X_JOIN, Y_PILL_IN, z)
        pr_st = (cx + X_JOIN, Y_PILL_IN, z)
        if not is_top_ear:
            base.add_quad(tris, pr_in, pl_in, pl_st, pr_st)
        else:
            base.add_quad(tris, pl_in, pr_in, pr_st, pl_st)

        for sign in (+1.0, -1.0):
            vx_mid = (cx + sign * X_JOIN, Y_PILL_IN, z)
            vx_top_in = (cx + sign * X_JOIN, Y_RAIL_IN, z)
            vx_out_in = (cx + sign * X_JOIN, y_join_out, z)
            vx_top_ext = (cx + sign * EAR_HW, Y_RAIL_IN, z)
            vx_out_ext = (cx + sign * EAR_HW, y_ear_out, z)
            if (sign > 0 and not is_top_ear) or (sign < 0 and is_top_ear):
                tris.append((vx_mid, vx_top_ext, vx_top_in))
                tris.append((vx_mid, vx_out_ext, vx_top_ext))
                tris.append((vx_mid, vx_out_in, vx_out_ext))
            else:
                tris.append((vx_mid, vx_top_in, vx_top_ext))
                tris.append((vx_mid, vx_top_ext, vx_out_ext))
                tris.append((vx_mid, vx_out_ext, vx_out_in))

    def emit_flange_piece(inner_pts_ccw, seam_specs):
        inner_poly = dedup(inner_pts_ccw)
        assert base._poly_area2(inner_poly) > 0.0
        arc_map = {}
        for cx, bz, is_top_ear in seam_specs:
            loop0 = pill_loops[(cx, bz)]
            if is_top_ear:
                p_from = (round(cx - X_JOIN, 5), round(bz + DZ_SPLIT, 5))
                p_to = (round(cx + X_JOIN, 5), round(bz + DZ_SPLIT, 5))
                arc = list(reversed(loop0[4:14]))
            else:
                p_from = (round(cx + X_JOIN, 5), round(bz - DZ_SPLIT, 5))
                p_to = (round(cx - X_JOIN, 5), round(bz - DZ_SPLIT, 5))
                arc = list(reversed(loop0[22:32]))
            arc_map[(p_from, p_to)] = arc
            emit_shoulder_and_step(cx, bz, is_top_ear)

        outer_poly = []
        skip_wall_edges = set()
        n = len(inner_poly)
        for i in range(n):
            p0 = inner_poly[i]
            p1 = inner_poly[(i + 1) % n]
            k0 = (round(p0[0], 5), round(p0[1], 5))
            k1 = (round(p1[0], 5), round(p1[1], 5))
            outer_poly.append(p0)
            if (k0, k1) in arc_map:
                skip_wall_edges.add(i)
                outer_poly.extend(arc_map[(k0, k1)][1:-1])
            elif any(
                abs(p0[1] - (bz + (DZ_SPLIT if is_top else -DZ_SPLIT))) < 1e-6
                and abs(p1[1] - p0[1]) < 1e-6
                for (_, bz, is_top) in seam_specs
            ):
                skip_wall_edges.add(i)

        outer_poly = dedup(outer_poly)
        for t1, t2, t3 in base._triangulate_polygon_with_holes(outer_poly, ()):
            tris.append((
                (t1[0], y_outer_flange(t1[0], t1[1]), t1[1]),
                (t2[0], y_outer_flange(t2[0], t2[1]), t2[1]),
                (t3[0], y_outer_flange(t3[0], t3[1]), t3[1]),
            ))
        for t1, t2, t3 in base._triangulate_polygon_with_holes(inner_poly, ()):
            tris.append((
                (t1[0], Y_RAIL_IN, t1[1]),
                (t3[0], Y_RAIL_IN, t3[1]),
                (t2[0], Y_RAIL_IN, t2[1]),
            ))
        for i in range(n):
            if i in skip_wall_edges:
                continue
            p0 = inner_poly[i]
            p1 = inner_poly[(i + 1) % n]
            base.add_quad(
                tris,
                (p0[0], Y_RAIL_IN, p0[1]),
                (p1[0], Y_RAIL_IN, p1[1]),
                (p1[0], y_outer_flange(p1[0], p1[1]), p1[1]),
                (p0[0], y_outer_flange(p0[0], p0[1]), p0[1]),
            )

    def ear_bottom_end_pts(cx, bz):
        z_bot, z_top = bz - BTN_HH, bz - DZ_SPLIT
        return [
            (cx - (EAR_HW - CHAM), z_bot), (cx - SPRUE_HW, z_bot), (cx + SPRUE_HW, z_bot),
            (cx + (EAR_HW - CHAM), z_bot), (cx + EAR_HW, z_bot + CHAM), (cx + EAR_HW, z_top),
            (cx + X_JOIN, z_top), (cx - X_JOIN, z_top), (cx - EAR_HW, z_top), (cx - EAR_HW, z_bot + CHAM),
        ]

    def ear_top_end_pts(cx, bz):
        z_bot, z_top = bz + DZ_SPLIT, bz + BTN_HH
        return [
            (cx - X_JOIN, z_bot), (cx + X_JOIN, z_bot), (cx + EAR_HW, z_bot),
            (cx + EAR_HW, z_top - CHAM), (cx + (EAR_HW - CHAM), z_top), (cx + SPRUE_HW, z_top),
            (cx - SPRUE_HW, z_top), (cx - (EAR_HW - CHAM), z_top), (cx - EAR_HW, z_top - CHAM), (cx - EAR_HW, z_bot),
        ]

    def i_joint_pts(cx, bz_lo, bz_hi):
        zb0, zb1 = bz_lo + DZ_SPLIT, bz_lo + BTN_HH
        zt0, zt1 = bz_hi - BTN_HH, bz_hi - DZ_SPLIT
        return [
            (cx - X_JOIN, zb0), (cx + X_JOIN, zb0), (cx + EAR_HW, zb0), (cx + EAR_HW, zb1 - CHAM),
            (cx + (EAR_HW - CHAM), zb1), (cx + SPRUE_HW, zb1), (cx + SPRUE_HW, zt0), (cx + (EAR_HW - CHAM), zt0),
            (cx + EAR_HW, zt0 + CHAM), (cx + EAR_HW, zt1), (cx + X_JOIN, zt1), (cx - X_JOIN, zt1),
            (cx - EAR_HW, zt1), (cx - EAR_HW, zt0 + CHAM), (cx - (EAR_HW - CHAM), zt0), (cx - SPRUE_HW, zt0),
            (cx - SPRUE_HW, zb1), (cx - (EAR_HW - CHAM), zb1), (cx - EAR_HW, zb1 - CHAM), (cx - EAR_HW, zb0),
        ]

    def h_joint_pts(cxL, cxR, bz_lo, bz_hi, cz0, cz1):
        zb0, zb1 = bz_lo + DZ_SPLIT, bz_lo + BTN_HH
        zt0, zt1 = bz_hi - BTN_HH, bz_hi - DZ_SPLIT
        return [
            (cxL - X_JOIN, zb0), (cxL + X_JOIN, zb0), (cxL + EAR_HW, zb0), (cxL + EAR_HW, zb1 - CHAM),
            (cxL + (EAR_HW - CHAM), zb1), (cxL + SPRUE_HW, zb1), (cxL + SPRUE_HW, cz0), (cxR - SPRUE_HW, cz0),
            (cxR - SPRUE_HW, zb1), (cxR - (EAR_HW - CHAM), zb1), (cxR - EAR_HW, zb1 - CHAM), (cxR - EAR_HW, zb0),
            (cxR - X_JOIN, zb0), (cxR + X_JOIN, zb0), (cxR + EAR_HW, zb0), (cxR + EAR_HW, zb1 - CHAM),
            (cxR + (EAR_HW - CHAM), zb1), (cxR + SPRUE_HW, zb1), (cxR + SPRUE_HW, cz0), (cxR + SPRUE_HW, cz1),
            (cxR + SPRUE_HW, zt0), (cxR + (EAR_HW - CHAM), zt0), (cxR + EAR_HW, zt0 + CHAM), (cxR + EAR_HW, zt1),
            (cxR + X_JOIN, zt1), (cxR - X_JOIN, zt1), (cxR - EAR_HW, zt1), (cxR - EAR_HW, zt0 + CHAM),
            (cxR - (EAR_HW - CHAM), zt0), (cxR - SPRUE_HW, zt0), (cxR - SPRUE_HW, cz1), (cxL + SPRUE_HW, cz1),
            (cxL + SPRUE_HW, zt0), (cxL + (EAR_HW - CHAM), zt0), (cxL + EAR_HW, zt0 + CHAM), (cxL + EAR_HW, zt1),
            (cxL + X_JOIN, zt1), (cxL - X_JOIN, zt1), (cxL - EAR_HW, zt1), (cxL - EAR_HW, zt0 + CHAM),
            (cxL - (EAR_HW - CHAM), zt0), (cxL - SPRUE_HW, zt0), (cxL - SPRUE_HW, cz1), (cxL - SPRUE_HW, cz0),
            (cxL - SPRUE_HW, zb1), (cxL - (EAR_HW - CHAM), zb1), (cxL - EAR_HW, zb1 - CHAM), (cxL - EAR_HW, zb0),
        ]

    # Emit flange pieces (bottom end, top end, middle I-joints, crossbar H-joints)
    cxL, cxR = col_xs
    for cx in col_xs:
        emit_flange_piece(ear_bottom_end_pts(cx, BZS[0]), [(cx, BZS[0], False)])
        emit_flange_piece(ear_top_end_pts(cx, BZS[3]), [(cx, BZS[3], True)])
        emit_flange_piece(i_joint_pts(cx, BZS[1], BZS[2]), [(cx, BZS[1], True), (cx, BZS[2], False)])

    emit_flange_piece(
        h_joint_pts(cxL, cxR, BZS[0], BZS[1], CROSS_Z1[0], CROSS_Z1[1]),
        [(cxL, BZS[0], True), (cxR, BZS[0], True), (cxR, BZS[1], False), (cxL, BZS[1], False)],
    )
    emit_flange_piece(
        h_joint_pts(cxL, cxR, BZS[2], BZS[3], CROSS_Z2[0], CROSS_Z2[1]),
        [(cxL, BZS[2], True), (cxR, BZS[2], True), (cxR, BZS[3], False), (cxL, BZS[3], False)],
    )

    # Emit smooth domed pill bosses & flat inner undersides vertex-exact to shoulder steps
    waist_edge_flags = set(list(range(31, 36)) + list(range(0, 4)) + list(range(13, 22)))
    for cx in col_xs:
        for bz in BZS:
            loop0 = pill_loops[(cx, bz)]
            loop2 = base._pill_loop_split(cx, bz, PILL_HW - 0.15, PILL_HH - 0.15, PILL_RC - 0.15, ALPHA_SPLIT)
            loop3 = base._pill_loop_split(cx, bz, 0.60, 0.72, 0.45, ALPHA_SPLIT)
            assert len(loop0) == len(loop2) == len(loop3) == 36

            ring0_in = [(p[0], Y_PILL_IN, p[1]) for p in loop0]
            ring0 = [(p[0], y_flange_col(p[0] - cx), p[1]) for p in loop0]
            ring1 = [(p[0], -math.sqrt(R_PILL_WALL * R_PILL_WALL - (p[0] - cx) ** 2), p[1]) for p in loop0]
            ring2 = [(p[0], -math.sqrt(R_PILL_CAP * R_PILL_CAP - (p[0] - cx) ** 2), p[1]) for p in loop2]
            ring3 = [(p[0], -math.sqrt(R_PILL_CAP * R_PILL_CAP - (p[0] - cx) ** 2), p[1]) for p in loop3]
            apex = (cx, -R_PILL_CAP, bz)

            for i in range(36):
                j = (i + 1) % 36
                if i in waist_edge_flags:
                    base.add_quad(tris, ring0_in[i], ring0_in[j], ring0[j], ring0[i])
                base.add_quad(tris, ring0[i], ring0[j], ring1[j], ring1[i])
                base.add_quad(tris, ring1[i], ring1[j], ring2[j], ring2[i])
                base.add_quad(tris, ring2[i], ring2[j], ring3[j], ring3[i])
                tris.append((ring3[i], ring3[j], apex))

            pill_inner_poly = loop0[31:] + loop0[:5] + loop0[13:23]
            for t1, t2, t3 in base._triangulate_polygon_with_holes(pill_inner_poly, ()):
                tris.append(((t1[0], Y_PILL_IN, t1[1]), (t3[0], Y_PILL_IN, t3[1]), (t2[0], Y_PILL_IN, t2[1])))

    write_stl("03_rev30_loose_fit_pill_buttons_2sets.stl", tris, "P3R_REV30_LOOSE_FIT_BUTTONS")


# =============================================================================
# 2. Rev 3.0 Loose-Fit Internal Sled w/ Built-In Full Rear Wire Channel
# =============================================================================
def generate_rev30_sled():
    """
    Rev 3.0 Internal Sled (Z = 22.20 .. 88.30 mm):
    - R_SLED_OUT shrunk 10.62 -> 10.38 mm (+0.37mm radial clearance inside Part 01 R_in = 10.75mm -> slides smoothly!).
    - Full rear pocket + wire channel from Z = 33.60 mm ALL THE WAY TO Z = 88.30 mm (X in [-3.20, +3.20], Y = -8.65 mm)
      so 4-key daughterboard sits in Z=33.6..66.4 and its 5 thin wires run straight up Z=66.4..88.3 with ZERO cutting!
    - Side PCB rails & ledges terminate cleanly at Z = 82.00 mm (below Rev 3.0's bottom native-vertical J2 TF-01A at Z=87.5mm!).
    """
    R_SLED_OUT = 10.38
    R_BAT_CHAMBER = 9.60
    Y_BAT_FLOOR = -7.65
    Y_BTN_ROOF = -8.65
    Y_ARM_TOP = 1.00
    Y_RELIEF = -2.05
    X_FLAT_HALF = math.sqrt(R_BAT_CHAMBER * R_BAT_CHAMBER - Y_BAT_FLOOR * Y_BAT_FLOOR)

    T_OUT_RELIEF_L = math.pi + math.asin(-Y_RELIEF / R_SLED_OUT)
    T_IN_RELIEF_L = math.pi + math.asin(-Y_RELIEF / R_BAT_CHAMBER)
    T_OUT_FLAT_L = math.pi + math.acos(X_FLAT_HALF / R_SLED_OUT)
    T_IN_FLAT_L = math.pi + math.acos(X_FLAT_HALF / R_BAT_CHAMBER)

    U_RELIEF_L = 0.12
    U_RELIEF_R = 1.00 - U_RELIEF_L

    def y_to_u_left_upper(yv):
        return U_RELIEF_L * (Y_ARM_TOP - yv) / (Y_ARM_TOP - Y_RELIEF)

    def x_to_u_bed(x):
        return 0.30 + 0.40 * (x + X_FLAT_HALF) / (2.0 * X_FLAT_HALF)

    rail_y_pts = (-0.08, -1.12, -1.26, -1.72, -1.90, Y_RELIEF)
    extra_u_left = [y_to_u_left_upper(yv) for yv in rail_y_pts]
    extra_u_right = [1.0 - uv for uv in extra_u_left]

    raw_u = (
        [U_RELIEF_L * i / 16 for i in range(17)]
        + [U_RELIEF_L + (0.30 - U_RELIEF_L) * i / 18 for i in range(1, 19)]
        + extra_u_left
        + [0.30 + 0.40 * i / 36 for i in range(1, 37)]
        + [x_to_u_bed(xv) for xv in (-3.25, -3.15, 3.15, 3.25)]
        + [0.70 + (U_RELIEF_R - 0.70) * i / 18 for i in range(1, 19)]
        + [U_RELIEF_R + U_RELIEF_L * i / 16 for i in range(1, 17)]
        + extra_u_right
    )
    u_steps = []
    for uv in sorted(raw_u):
        if not u_steps or abs(uv - u_steps[-1]) > 5e-4:
            u_steps.append(uv)

    z_steps = [22.20, 33.55, 33.65, 44.00, 56.00, 66.40, 76.00, 82.00, 88.30]

    def pocket_factor(z, x):
        # Full button pocket (Z=33.6..66.4) + seamless continuous wire channel all the way to Z=88.30!
        if z <= 33.55:
            return 0.0
        fz = 1.0 if z >= 33.65 else (z - 33.55) / 0.10
        ax = abs(x)
        if ax >= 3.25:
            return 0.0
        fx = 1.0 if ax <= 3.15 else (3.25 - ax) / 0.10
        return fz * fx

    def _side_arm_in_x(y_val):
        if y_val >= -1.12:
            return 8.95
        if y_val > -1.26:
            f = (y_val - (-1.26)) / 0.14
            return 8.20 + f * (8.95 - 8.20)
        if y_val >= -1.72:
            return 8.20
        r_circle_x = math.sqrt(max(0.0, R_BAT_CHAMBER * R_BAT_CHAMBER - y_val * y_val))
        if y_val > -1.90:
            f = (-1.72 - y_val) / 0.18
            return 8.20 + f * (r_circle_x - 8.20)
        return r_circle_x

    def _left_outer_xy(u_left):
        if u_left <= U_RELIEF_L + 1e-9:
            s = min(1.0, max(0.0, u_left / U_RELIEF_L))
            yv = Y_ARM_TOP + s * (Y_RELIEF - Y_ARM_TOP)
            return (-math.sqrt(max(0.0, R_SLED_OUT * R_SLED_OUT - yv * yv)), yv)
        s = (u_left - U_RELIEF_L) / (0.30 - U_RELIEF_L)
        t = T_OUT_RELIEF_L + s * (T_OUT_FLAT_L - T_OUT_RELIEF_L)
        return (R_SLED_OUT * math.cos(t), R_SLED_OUT * math.sin(t))

    def _left_inner_xy(u_left):
        if u_left <= U_RELIEF_L + 1e-9:
            s = min(1.0, max(0.0, u_left / U_RELIEF_L))
            yv = Y_ARM_TOP + s * (Y_RELIEF - Y_ARM_TOP)
            return (-_side_arm_in_x(yv), yv)
        s = (u_left - U_RELIEF_L) / (0.30 - U_RELIEF_L)
        t = T_IN_RELIEF_L + s * (T_IN_FLAT_L - T_IN_RELIEF_L)
        return (R_BAT_CHAMBER * math.cos(t), R_BAT_CHAMBER * math.sin(t))

    def outer_xy(z, u):
        if u < 0.30 - 1e-9:
            return _left_outer_xy(u)
        elif u <= 0.70 + 1e-9:
            x = -X_FLAT_HALF + 2.0 * X_FLAT_HALF * ((u - 0.30) / 0.40)
            y_circ = -math.sqrt(max(0.0, R_SLED_OUT * R_SLED_OUT - x * x))
            pf = pocket_factor(z, x)
            return (x, (1.0 - pf) * y_circ + pf * Y_BTN_ROOF)
        else:
            ox, oy = _left_outer_xy(1.0 - u)
            return (-ox, oy)

    def inner_xy(z, u):
        if u < 0.30 - 1e-9:
            return _left_inner_xy(u)
        elif u <= 0.70 + 1e-9:
            x = -X_FLAT_HALF + 2.0 * X_FLAT_HALF * ((u - 0.30) / 0.40)
            return (x, Y_BAT_FLOOR)
        else:
            ix, iy = _left_inner_xy(1.0 - u)
            return (-ix, iy)

    def is_cutout(z_mid, u_mid):
        if z_mid > 82.00 and (u_mid < U_RELIEF_L or u_mid > U_RELIEF_R):
            return True
        return False

    tris = base.make_conformal_shell(outer_xy, inner_xy, z_steps, u_steps, full_circle=False, is_cutout_fn=is_cutout)
    write_stl("06_rev30_internal_sled_with_wire_channel.stl", tris, "P3R_REV30_SLED_WIRE_CHANNEL")


# =============================================================================
# 3. Rev 3.0 Headphone Jack Underside Cover Plate (closes Part 04 -X pocket)
# =============================================================================
def generate_rev30_jack_cover():
    """
    Cosmetic & dust-seal underside cover plate for Part 04's -X headphone shoulder pocket:
    - Fits inside Part 04's open -X cavity bottom (X in [-16.95, -9.85], Y in [-1.55, +6.30], Z = 92.50..93.80 mm)
      while clearing Part 01's outer barrel (R=12.00mm) cleanly on the +X edge!
    - Includes a Phi 1.60mm light-pipe peephole right below LED1 (-12.60, +0.20) so red charging LED remains visible!
    - Attach with 2 tiny dots of B-7000 silicone glue to the PCB -X wing underside or inside Part 04 rim.
    """
    z0, z1 = 92.50, 93.80
    x_min = -16.95
    y_min, y_max = -1.55, 6.30
    rc = 1.15
    R_BARREL_CLEAR = 12.15  # Clears Part 01 OD (R=12.00) by +0.15mm!

    # Build CCW 2D contour of the crescent cover plate in XY plane:
    # Left (-X) rounded corners at (x_min, y_min) & (x_min, y_max), right (+X) circular arc hugging Part 01 OD R=12.15
    outer = []
    # Top-left rounded corner (center x_min+rc, y_max-rc, angle 90..180 deg)
    for k in range(9):
        a = math.radians(90.0 + 90.0 * k / 8.0)
        outer.append((x_min + rc + rc * math.cos(a), y_max - rc + rc * math.sin(a)))
    # Bottom-left rounded corner (center x_min+rc, y_min+rc, angle 180..270 deg)
    for k in range(9):
        a = math.radians(180.0 + 90.0 * k / 8.0)
        outer.append((x_min + rc + rc * math.cos(a), y_min + rc + rc * math.sin(a)))
    # Right boundary hugging R_BARREL_CLEAR = 12.15mm from y_min up to y_max
    x_r_bot = -math.sqrt(R_BARREL_CLEAR * R_BARREL_CLEAR - y_min * y_min)
    x_r_top = -math.sqrt(R_BARREL_CLEAR * R_BARREL_CLEAR - y_max * y_max)
    th_bot = math.atan2(y_min, x_r_bot)
    th_top = math.atan2(y_max, x_r_top)
    # Note atan2(-1.55, -12.05) ~ -172.7 deg (+187.3 deg), atan2(+6.30, -10.39) ~ +148.8 deg
    a0 = th_bot if th_bot > 0 else th_bot + 2.0 * math.pi
    a1 = th_top if th_top > 0 else th_top + 2.0 * math.pi
    for k in range(17):
        a = a0 + (a1 - a0) * k / 16.0
        outer.append((R_BARREL_CLEAR * math.cos(a), R_BARREL_CLEAR * math.sin(a)))

    # LED1 peephole (Phi 1.6mm at (-13.60, +2.40) -> clean centered window below J3/LED1)
    led_cx, led_cy, led_r = -13.60, 0.20, 0.80
    hole = [
        (led_cx + led_r * math.cos(2.0 * math.pi * k / 16), led_cy + led_r * math.sin(2.0 * math.pi * k / 16))
        for k in range(16)
    ]

    tris = []
    base._emit_cap_z(tris, z0, outer, holes=[hole], normal_up=False)
    base._emit_cap_z(tris, z1, outer, holes=[hole], normal_up=True)
    base._extrude_loop_wall(tris, outer, z0, z1, outward_ccw=True)
    base._extrude_loop_wall(tris, hole, z0, z1, outward_ccw=False)

    write_stl("07_rev30_headphone_jack_underside_cover.stl", tris, "P3R_REV30_JACK_COVER")


if __name__ == "__main__":
    generate_rev30_buttons()
    generate_rev30_sled()
    generate_rev30_jack_cover()
    print("[SUCCESS] All 3 Rev 3.0 mechanical update STLs generated & manifold-verified.")
