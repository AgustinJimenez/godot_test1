"""Turns a GVHMR clip json so the body faces the game's forward (+Z of the SMPL-X body, like the HY-Motion clips): a side-on video leaves the root
heading at an arbitrary angle. Rotates the pelvis orientation and the root translation about the vertical by minus the mean heading.
  python tools/gvhmr/face_forward.py clip.json [heading_offset_deg]
Prints the heading it removed (degrees)."""
import json
import sys

import numpy as np
from scipy.spatial.transform import Rotation as R

path = sys.argv[1]
offset = float(sys.argv[2]) if len(sys.argv) > 2 else 0.0
d = json.load(open(path, encoding="utf-8"))
rot = np.array(d["rotations"])
pelvis = R.from_rotvec(rot[:, 0:3])
fwd = pelvis.apply([0.0, 0.0, 1.0])
heading = float(np.arctan2(fwd[:, 0].mean(), fwd[:, 2].mean()))
turn = R.from_euler("y", -heading + np.radians(offset))
rot[:, 0:3] = (turn * pelvis).as_rotvec()
d["rotations"] = rot.tolist()
d["transl"] = turn.apply(np.array(d["transl"])).tolist()
json.dump(d, open(path, "w", encoding="utf-8"))
print("removed heading %.1f deg" % np.degrees(heading))
