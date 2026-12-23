#!/usr/bin/env python3
"""Angelic player models for Angels95 -> GameData/Pawn/Player/Angel_*.glb + roster entries in characters.cfg.

  python3 -I tools/gen_angel_players.py [repo_root]

Four static (A-pose, feet at y=0, ~1.8 tall without halo/wings) models in the style of the game logo - a robed, winged,
softly glowing figure - one per roster entry:
  seraph       white-gold robe, three wing pairs, double halo          (the logo's angel)
  dissociate   lilac / cyan, torn wings, a broken halo                  ('dissociating')
  reincarnate  hooded ash-grey cloak, one whole wing + one bare-bone wing, ember halo   ('reincarnational')
  sentinel     plate armour, winged helm, short wings, thin halo
Textures are embedded in each GLB (the roster entries need no `texture=` key).
Shares the GLB writer / materials with tools/gen_moonlit_hill.py (imported, not run); the geometry is in
tools/angel_player_detail.py, palettes and textures in tools/angel_models.py.
"""
import importlib.util, os, re, sys, tempfile
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.abspath(os.path.join(HERE, ".."))
sys.argv = [sys.argv[0], ROOT]                                  # gen_moonlit_hill reads argv[1] as the repo root at import

def load(name, path):
    sp = importlib.util.spec_from_file_location(name, path); m = importlib.util.module_from_spec(sp); sys.modules[name] = m; sp.loader.exec_module(m); return m

M = load("gen_moonlit_hill", os.path.join(HERE, "gen_moonlit_hill.py"))
A = load("angel_models", os.path.join(HERE, "angel_models.py"))
D = load("angel_player_detail", os.path.join(HERE, "angel_player_detail.py"))

PLAYER_DIR = os.path.join(ROOT, "GameData", "Pawn", "Player")
ROSTER = [
    ("seraph", "Angel_Seraph", "Seraph", 3,
     "The angel from the old logo. Her halo counts everyone she has carried across; it has never once come out even."),
    ("dissociate", "Angel_Dissociate", "Dissociate", 4,
     "Half of her is still on the other side. The wings tear a little more each respawn, and she has stopped minding."),
    ("reincarnate", "Angel_Reincarnate", "Reincarnate", 5,
     "One wing kept, one wing given back. He has died here before - the hood remembers, he does not."),
    ("sentinel", "Angel_Sentinel", "Sentinel", 7,
     "Plate over feathers. Posted at the threshold of the Ethereal Temples; nobody told him the war ended."),
]
GEN_A = "; >>> GENERATED angels (tools/gen_angel_players.py)"
GEN_B = "; <<< GENERATED angels"

BODY = {}                                                       # id -> body_height for characters.cfg

def body_fraction(mb, vid):
    """Feet to top of head (the face loft, + 3 cm for hair / hood) over the whole model's height (wings, halo, spear)."""
    zs = [p[2] for P, _, _ in mb.sub.values() for p in P]
    lo, hi = min(zs), max(zs)
    head = max(p[2] for p in mb.sub["%s_face" % vid][0]) + 0.03
    return min(1.0, (head - lo) / (hi - lo))

def build_models(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    tmp = tempfile.mkdtemp(); M.MODELDIR = out_dir
    for i, (vid, fname, _n, _a, _b) in enumerate(ROSTER):
        A.register_materials(M, vid, tmp, seed=10 + i * 31)
        mb = D.build_angel(M, fname, vid, A.VARIANTS[vid], seed=5 + i)
        BODY[vid] = body_fraction(mb, vid)
        tris = M.write_glb(fname, mb)
        print("%-18s %5d tris  body_height=%.3f" % (fname + ".glb", tris, BODY[vid]))
        # robe-less twin for worn leg armour: same bounds as the robed model so scale, feet and gear anchors carry over
        lb = D.build_angel(M, fname + "_Legs", vid, A.VARIANTS[vid], seed=5 + i, legs=True)
        zs = lambda b: [p[2] for P, _, _ in b.sub.values() for p in P]
        lo, hi = min(zs(mb)), max(zs(mb)); llo, lhi = min(zs(lb)), max(zs(lb))
        if llo > lo + 1e-4 or lhi < hi - 1e-4 or llo < lo - 0.02 or lhi > hi + 1e-4:
            print("   note: legs bounds %.3f..%.3f vs %.3f..%.3f" % (llo, lhi, lo, hi))
        if abs(llo - lo) > 1e-5:                                            # pin the feet to the robed model's bottom
            dz = lo - llo
            for m_, (P_, N_, U_) in lb.sub.items(): P_[:] = [np.array([q[0], q[1], q[2] + dz]) for q in P_]
        lt = M.write_glb(fname + "_Legs", lb)
        print("%-18s %5d tris" % (fname + "_Legs.glb", lt))

def update_cfg(path, out_path):
    text = open(path, encoding="utf-8", newline="").read(); crlf = "\r\n" in text; t = text.replace("\r\n", "\n")
    # strip an earlier generated block
    if GEN_A in t:
        a = t.index(GEN_A); b = t.index(GEN_B) + len(GEN_B)
        t = t[:a].rstrip("\n") + "\n" + t[b:].lstrip("\n")
    m = re.search(r"^Order=(.*)$", t, re.M); base = [x.strip() for x in m.group(1).split(",") if x.strip() and x.strip() not in [r[0] for r in ROSTER]]
    t = t[:m.start()] + "Order=" + ",".join(base + [r[0] for r in ROSTER]) + t[m.end():]
    blk = [GEN_A, "; Angelic roster - see the header of tools/gen_angel_players.py. Static A-pose meshes with embedded textures.", ""]
    for vid, fname, name, acc, bio in ROSTER:
        blk += ["[%s]" % vid, "name=%s" % name, "mesh=GameData/Pawn/Player/%s.glb" % fname, "mesh_legs=GameData/Pawn/Player/%s_Legs.glb" % fname, "mesh_type=static", "bio=%s" % bio, "accent=%d" % acc]
        if vid in BODY: blk.append("body_height=%.3f" % BODY[vid])
        blk.append("")
    blk.append(GEN_B)
    t = t.rstrip("\n") + "\n\n" + "\n".join(blk) + "\n"
    if crlf: t = t.replace("\n", "\r\n")
    open(out_path, "w", encoding="utf-8", newline="").write(t)

if __name__ == "__main__":
    build_models(PLAYER_DIR)
    cfg = os.path.join(PLAYER_DIR, "characters.cfg")
    update_cfg(cfg, cfg)
    print("roster updated:", cfg)
