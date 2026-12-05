#!/usr/bin/env python3
"""
prep_fp.py - builds Peter's FIRST-PERSON body (v2).

Output (in <assets>):
  peter_fp.glb       torso + arms (head removed so the camera can sit at his eyes), REST pose
  peter_fp_keys.bin  per key pose: vertex positions+normals, plus where the held item(s) must be

Keys:  0 = REST (arms down)
       for each item i (0 cart, 1 whiskey, 2 nic, 3 joint, 4 lighter):
          1+3i  HOLD      2+3i  USE (at the lips / flicking)      3+3i  X  (cart: INSPECT, joint: LIGHTING it, others = USE)

Arms are solved with 2-bone IK so the FIST lands on the item, and the wrist is ROLLED so the finger-wrap axis
runs along the item (that is what makes it look like a real grip).  The resulting item axes are exported,
the game places items from them, so hand and item can never drift apart.

Usage: python3 tools/prep_fp.py <originals-folder> <assets-folder>
"""
import sys, os, struct
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import prep_assets as pa

EYE = np.array([0.0, 168.0, 14.0])      # camera position in Peter's space (cm); +Z forward, +X = his left


def cam_to_char(p):                      # camera space (m) -> Peter space (cm)
    return np.array([-p[0] * 100.0, EYE[1] + p[1] * 100.0, EYE[2] - p[2] * 100.0])


def axis_cam(ax, az):                    # Rx(ax) * Rz(az) * (0,1,0)
    ax, az = np.radians(ax), np.radians(az)
    return np.array([-np.sin(az), np.cos(az) * np.cos(ax), np.cos(az) * np.sin(ax)])


def unit(v): v = np.asarray(v, float); return v / np.linalg.norm(v)


# name, length(m), gripFrac, HOLD(pos, ax, az), USE(pos, ax, az), X(pos, axis-vector) | "LIGHT" | None
ITEMS = [
    ("cart",    0.16, 0.22, ((0.19, -0.16, -0.34), -12, 14), ((0.02, -0.11, -0.24), 78, 0),  ((0.00, -0.035, -0.30), unit([0.95, 0.30, 0.0]))),
    ("whiskey", 0.30, 0.12, ((0.25, -0.22, -0.42),  -8, 12), ((0.04, -0.06, -0.34), 118, 0), None),
    ("nicvape", 0.13, 0.10, ((0.20, -0.17, -0.32), -10, 12), ((0.02, -0.12, -0.22),  72, 0), None),
    ("joint",   0.11, 0.18, ((0.18, -0.15, -0.30), -20, 10), ((0.015, -0.095, -0.22), 64, 0), "LIGHT"),
    ("lighter", 0.058, 0.0, ((0.18, -0.15, -0.30), -10,  8), ((0.16, -0.13, -0.30),  -4, 6), None),
]
LEFT_REST = np.array([17.0, 146.0, 42.0])          # relaxed left hand, low-left of the view
REST_R = np.array([-24.0, 118.0, 14.0]); REST_L = np.array([24.0, 118.0, 14.0])
FINGERS = {"Index": (62, 72, 50), "Middle": (68, 78, 52), "Ring": (72, 80, 55), "Pinky": (75, 80, 55), "Thumb": (18, 28, 22)}


def rot_y(a): c, s = np.cos(a), np.sin(a); return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rot_z(a): c, s = np.cos(a), np.sin(a); return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def rot_axis(k, a):
    k = unit(k); K = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * (K @ K)


def rot_between(a, b):
    a = unit(a); b = unit(b)
    v = np.cross(a, b); s = np.linalg.norm(v); c = float(np.dot(a, b))
    if s < 1e-8:
        return np.eye(3) if c > 0 else -np.eye(3) + 2 * np.outer(a, a)
    return rot_axis(v / s, np.arctan2(s, c))


def pivot_rot(pivot, R):
    M = np.eye(4); M[:3, :3] = R
    T1 = np.eye(4); T1[:3, 3] = pivot
    T2 = np.eye(4); T2[:3, 3] = -np.asarray(pivot)
    return T1 @ M @ T2


def two_bone(S, T, L1, L2, pole):
    d = np.linalg.norm(T - S); d = min(d, (L1 + L2) * 0.995)
    dirv = (T - S) / np.linalg.norm(T - S)
    a = (L1 * L1 - L2 * L2 + d * d) / (2 * d)
    h = np.sqrt(max(L1 * L1 - a * a, 0.0))
    perp = pole - dirv * np.dot(pole, dirv); perp /= np.linalg.norm(perp)
    return S + dirv * a + perp * h, S + dirv * d


def main():
    if len(sys.argv) != 3:
        print(__doc__); sys.exit(1)
    src, dst = sys.argv[1], sys.argv[2]
    j, b = pa.read_glb(os.path.join(src, "peter_-_lod_man_character.glb"))
    skin = j["skins"][0]; joints = skin["joints"]
    ibm = pa.read_accessor(j, b, skin["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)
    rest = {n: np.linalg.inv(ibm[k]) for k, n in enumerate(joints)}
    names = {n: j["nodes"][n].get("name", "") for n in joints}
    find = lambda s: next(n for n in joints if s in names[n])
    kids = lambda n: j["nodes"][n].get("children", [])
    def subtree(n):
        out = [n]
        for c in kids(n): out += subtree(c)
        return out

    arms = {}
    for side in ("Left", "Right"):
        a, f, h = find(f"{side}Arm_"), find(f"{side}ForeArm_"), find(f"{side}Hand_")
        S, E, W = rest[a][:3, 3], rest[f][:3, 3], rest[h][:3, 3]
        arms[side] = dict(arm=a, fore=f, hand=h, S=S, E=E, W=W, L1=np.linalg.norm(E - S), L2=np.linalg.norm(W - E),
                          sub_arm=set(subtree(a)), sub_fore=set(subtree(f)), sub_hand=set(subtree(h)))

    def make_pose(spec):
        """spec[side] = ("wrist", target) | ("grip", gripPoint, desiredAxis).  returns posed joints, item axis (or None) per side"""
        posed = {n: rest[n].copy() for n in joints}
        axes = {}
        for side in ("Right", "Left"):
            A = arms[side]; sp = spec[side]
            pole = np.array([-0.35 if side == "Right" else 0.35, -1.0, -0.25])
            sign = 1.0 if side == "Right" else -1.0
            extra = {n: np.eye(4) for n in joints}
            for fname, angs in FINGERS.items():
                chain = [find(f"{side}Hand{fname}{i}_") for i in (1, 2, 3)]
                Ds = [pivot_rot(rest[jn][:3, 3], rot_z(sign * np.radians(ang))) for jn, ang in zip(chain, angs)]
                for k, jn in enumerate(chain):
                    M = np.eye(4)
                    for q in range(k + 1): M = M @ Ds[q]
                    below = set(subtree(chain[k + 1])) if k < 2 else set()
                    for n in subtree(jn):
                        if n not in below: extra[n] = M

            def build(wrist, roll, dev=0.0):
                E, Wp = two_bone(A["S"], wrist, A["L1"], A["L2"], pole)
                u = (E - A["S"]) / A["L1"]; f = (Wp - E) / np.linalg.norm(Wp - E)
                R_arm = rot_between(A["E"] - A["S"], u)
                D_arm = pivot_rot(A["S"], R_arm)
                d1 = unit(A["W"] - A["E"])
                D_fore = pivot_rot(A["E"], rot_between(d1, R_arm.T @ f))
                D_roll = pivot_rot(A["W"], rot_axis(d1, roll))
                D_flex = pivot_rot(A["W"], rot_y(sign * dev))                  # wrist deviation: the only wrist bend that moves the grip axis
                p = {}
                for n in A["sub_arm"]:
                    if n in A["sub_hand"]:
                        p[n] = D_arm @ D_fore @ D_roll @ D_flex @ extra[n] @ rest[n]
                    elif n in A["sub_fore"]:
                        p[n] = D_arm @ D_fore @ rest[n]
                    else:
                        p[n] = D_arm @ rest[n]
                return p

            def hand_z(p):
                R = p[A["hand"]][:3, :3] @ np.linalg.inv(rest[A["hand"]][:3, :3])
                return R @ np.array([0.0, 0.0, 1.0])

            def fist(p):
                pts = [p[find(f"{side}HandMiddle{i}_")][:3, 3] for i in (1, 2, 3)] + [p[find(f"{side}HandIndex2_")][:3, 3]]
                return np.mean(pts, axis=0)

            if sp[0] == "wrist":
                p = build(sp[1], 0.0); ax = None
            else:
                grip, want = sp[1], unit(sp[2]); w = grip.copy(); roll = 0.0; flex = 0.0
                for _ in range(4):
                    best = None
                    for fl in np.radians(np.arange(-30, 31, 10)):
                        for rr in np.radians(np.arange(0, 360, 5)):       # pick wrist roll + deviation that line the grip axis up
                            z = hand_z(build(w, rr, fl)); sc = abs(float(np.dot(z, want))) - 0.05 * abs(fl)
                            if best is None or sc > best[0]: best = (sc, rr, fl)
                    roll, flex = best[1], best[2]
                    w = w + (grip - fist(build(w, roll, flex)))           # then re-centre the fist on the grip point
                p = build(w, roll, flex)
                z = hand_z(p); ax = z if np.dot(z, want) >= 0 else -z
            for n, m in p.items(): posed[n] = m
            axes[side] = ax
        return posed, axes

    # ------------------------------------------------------------------ key poses
    keys = []          # (name, posed, rightCenter, rightAxis, leftCenter, leftAxis)   centres in camera metres
    Z3 = np.zeros(3)
    keys.append(("REST", make_pose({"Right": ("wrist", REST_R), "Left": ("wrist", REST_L)})[0], np.array([0.22, -0.50, -0.12]), np.array([0, 1.0, 0]), Z3, Z3))
    report = []
    for (name, ln, gf, hold, use, x) in ITEMS:
        poses = [("HOLD", hold[0], axis_cam(hold[1], hold[2]), None), ("USE", use[0], axis_cam(use[1], use[2]), None)]
        if x is None:
            poses.append(("X", use[0], axis_cam(use[1], use[2]), None))
        elif x == "LIGHT":                                  # joint at the lips + LEFT hand brings the lighter to its tip
            c = np.array(use[0]); ax = axis_cam(use[1], use[2]); tip = c - ax * (ln * 0.5)
            lc = tip + np.array([-0.030, -0.040, 0.010]); lax = unit([0.0, 1.0, 0.12])
            poses.append(("X", use[0], ax, (lc, lax)))
        else:                                               # cart inspect: held out across the view
            poses.append(("X", x[0], x[1], None))
        for tag, pos, ax, left in poses:
            center = np.array(pos); grip = cam_to_char(center - ax * (gf * ln))
            spec = {"Right": ("grip", grip, ax), "Left": ("wrist", LEFT_REST)}
            if left is not None:
                spec["Left"] = ("grip", cam_to_char(left[0]), left[1])
            posed, axes = make_pose(spec)
            rax = axes["Right"]; lax_out = axes["Left"] if left is not None else Z3
            keys.append((f"{name}_{tag}", posed, center, rax, (left[0] if left is not None else Z3), lax_out))
            report.append((f"{name}_{tag}", float(np.degrees(np.arccos(np.clip(np.dot(rax, ax), -1, 1))))))
    print("keys:", len(keys))
    print("grip-axis vs wanted-axis error (deg):", [(n, round(e)) for n, e in report])

    # ------------------------------------------------------------------ skin the kept meshes
    KEEP = [2, 3]
    def skin_mesh(mi, posed):
        p = j["meshes"][mi]["primitives"][0]
        P = pa.read_accessor(j, b, p["attributes"]["POSITION"]).astype(np.float64)
        N = pa.read_accessor(j, b, p["attributes"]["NORMAL"]).astype(np.float64)
        J = pa.read_accessor(j, b, p["attributes"]["JOINTS_0"]).astype(int)
        Wt = pa.read_accessor(j, b, p["attributes"]["WEIGHTS_0"]).astype(np.float64)
        mats = np.array([posed[n] @ ibm[k] for k, n in enumerate(joints)])
        Ph = np.c_[P, np.ones(len(P))]
        Pn = np.zeros_like(P); Nn = np.zeros_like(P)
        for k in range(4):
            M = mats[J[:, k]]
            Pn += Wt[:, k:k + 1] * np.einsum("nij,nj->ni", M, Ph)[:, :3]
            Nn += Wt[:, k:k + 1] * np.einsum("nij,nj->ni", M[:, :3, :3], N)
        Nn /= np.maximum(np.linalg.norm(Nn, axis=1, keepdims=True), 1e-9)
        return Pn, Nn

    rest_pose = keys[0][1]
    meshes_out = []
    for mi in KEEP:
        p = j["meshes"][mi]["primitives"][0]
        Prest, _ = skin_mesh(mi, rest_pose)
        idx = pa.read_accessor(j, b, p["indices"]).reshape(-1, 3).astype(int)
        cy = Prest[idx][:, :, 1].mean(axis=1)
        idx = idx[~(cy > 150.0)] if mi == 2 else idx          # drop head/neck so the camera isn't inside a skull
        used = np.unique(idx.reshape(-1))
        remap = -np.ones(len(Prest), int); remap[used] = np.arange(len(used))
        meshes_out.append(dict(mi=mi, used=used, idx=remap[idx], mat=p["material"],
                               uv=pa.read_accessor(j, b, p["attributes"]["TEXCOORD_0"]).astype(np.float64)[used]))

    key_blobs = []
    for k in keys:
        per = []
        for m in meshes_out:
            P, N = skin_mesh(m["mi"], k[1])
            per.append((P[m["used"]].astype(np.float32), N[m["used"]].astype(np.float32)))
        key_blobs.append(per)

    out = pa.GlbWriter(); tex_cache, mat_cache = {}, {}
    def get_mat(mi):
        if mi in mat_cache: return mat_cache[mi]
        m = j["materials"][mi]; sg = m["extensions"]["KHR_materials_pbrSpecularGlossiness"]; ti = sg["diffuseTexture"]["index"]
        if ti not in tex_cache:
            data, mime = pa.image_bytes(j, b, j["textures"][ti]["source"]); tex_cache[ti] = out.texture(data, mime)
        out.materials.append({"name": m.get("name", "m"), "doubleSided": True,
                              "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0.0, "roughnessFactor": 0.7,
                                                       "baseColorTexture": {"index": tex_cache[ti]}}})
        mat_cache[mi] = len(out.materials) - 1
        return mat_cache[mi]
    for k, m in enumerate(meshes_out):
        P, N = key_blobs[0][k]
        pa_ = out.accessor(P, 5126, "VEC3", 34962, True); na = out.accessor(N, 5126, "VEC3", 34962)
        ua = out.accessor(m["uv"].astype(np.float32), 5126, "VEC2", 34962)
        ia = out.accessor(m["idx"].reshape(-1).astype(np.uint16), 5123, "SCALAR", 34963)
        out.meshes.append({"name": f"fp{k}", "primitives": [{"attributes": {"POSITION": pa_, "NORMAL": na, "TEXCOORD_0": ua},
                                                              "indices": ia, "material": get_mat(m["mat"])}]})
        out.nodes.append({"name": f"fp{k}", "mesh": len(out.meshes) - 1})
    os.makedirs(dst, exist_ok=True)
    out.save(os.path.join(dst, "peter_fp.glb"))

    # keys.bin:  int numKeys, int numMeshes, int counts[numMeshes],
    #            per key: float itemPose[12] (rightCenter, rightAxis, leftCenter, leftAxis), then per mesh pos[3n] normal[3n]
    with open(os.path.join(dst, "peter_fp_keys.bin"), "wb") as f:
        f.write(struct.pack("<ii", len(keys), len(meshes_out)))
        f.write(struct.pack("<" + "i" * len(meshes_out), *[len(m["used"]) for m in meshes_out]))
        for k, per in zip(keys, key_blobs):
            f.write(np.concatenate([k[2], k[3], k[4], k[5]]).astype(np.float32).tobytes())
            for P, N in per:
                f.write(P.tobytes()); f.write(N.tobytes())
    print("wrote", os.path.getsize(os.path.join(dst, "peter_fp.glb")) // 1000, "KB glb,",
          os.path.getsize(os.path.join(dst, "peter_fp_keys.bin")) // 1000, "KB keys")


if __name__ == "__main__":
    main()
