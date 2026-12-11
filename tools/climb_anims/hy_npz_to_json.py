"""A HY-Motion 1.0 output .npz (Rh, trans, poses (T,156) = 52 SMPL-H joints, betas) -> the SMPL-X-shaped JSON `GvhmrPack` retargets (tools/gvhmr/smplx_motion_to_json.py does the work).
  python tools/climb_anims/hy_npz_to_json.py clip.npz out.json [SMPLX_NEUTRAL.npz]
The body shape is the neutral one (betas zero): the game character's own proportions come from the retarget. 30 fps.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

src, out = sys.argv[1], sys.argv[2]
model = sys.argv[3] if len(sys.argv) > 3 else "E:/repo/gvhmr/inputs/checkpoints/body_models/smplx/SMPLX_NEUTRAL.npz"
d = np.load(src, allow_pickle=True)
poses = d["poses"].astype(np.float64)
frames = poses.shape[0]
motion = {"global_orient": d["Rh"].astype(np.float64), "body_pose": poses[:, 3:66], "transl": d["trans"].astype(np.float64), "betas": np.zeros(10)}
tmp = Path(tempfile.mkdtemp()) / "motion.npz"
np.savez(tmp, **motion)
here = Path(__file__).resolve().parent.parent / "gvhmr" / "smplx_motion_to_json.py"
subprocess.run([sys.executable, str(here), model, str(tmp), out, "30"], check=True)
