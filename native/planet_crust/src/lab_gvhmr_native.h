#pragma once

// The scenes of tests/manual/animation that look at one retargeted clip: GVHMR's motion (a person in a video, as SMPL-X joints) and the older FBX clips.
// Their options are the `name=value` words after `--`.

#include "lab_check_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

// gvhmr_debug.tscn -- source=a.fbx manifest=b.character.json clip=c.res [at=1.0] [end=2.0]
// The directions of the bones of the source and of the retargeted character at one time, side by side with the angle between them: where a retarget leans or twists. With `end`, also how
// far each travels along its own facing.
class GvhmrDebug : public LabCheck {
	GDCLASS(GvhmrDebug, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// gvhmr_viewer.tscn -- target_model=b.fbx clip=c.res [source=a.fbx] [manifest=b.character.json] [at=2.0] [cam=x,y,z,tx,ty,tz] [shot=file.png]
// The clip on its own SMPL-X body (left) and on the character (right); `shot` saves a picture at `at` seconds and quits.
class GvhmrViewer : public LabCheck {
	GDCLASS(GvhmrViewer, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// gvhmr_feet.tscn -- manifest=b.character.json clip=c.res contacts=c_contacts.json [bone=ankle]   (tools/gvhmr/foot_report.py writes the contacts)
// How far each foot slides over the stretches where the source says it is planted, and its height there.
class GvhmrFeet : public LabCheck {
	GDCLASS(GvhmrFeet, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// gvhmr_editor_check.tscn: picks a GVHMR clip in the character editor and checks that the skeleton moves.
class GvhmrEditorCheck : public LabCheck {
	GDCLASS(GvhmrEditorCheck, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// gvhmr_library_check.tscn: the whole pack on two characters (GvhmrPack::add_to): every clip arrives, with tracks, a sane length and the hips near the floor, and a source that does not
// move leaves the character in its rest pose.
class GvhmrLibraryCheck : public LabCheck {
	GDCLASS(GvhmrLibraryCheck, LabCheck)

	bool neutral_torso(Skeleton3D *p_skeleton, const Dictionary &p_roles);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// gvhmr_retarget.tscn -- source_json=a.json target_manifest=b.character.json output=c.res [speed=1.4] [inplace=true] [hands=relaxed|fist] [contacts=a_contacts.json] [force_loop=true]
// Retargets one clip (a json of tools/gvhmr/smplx_motion_to_json.py) and saves it.
class GvhmrRetarget : public LabCheck {
	GDCLASS(GvhmrRetarget, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// als_retarget_viewer.tscn: the ALS mannequin's own clips on its own skeleton (left) and retargeted onto Y Bot by tools/retarget_cli.gd (right), one after another.
class AlsRetargetViewer : public Node3D {
	GDCLASS(AlsRetargetViewer, Node3D)

	AnimationPlayer *players[2] = {};
	int clip = 0;

	void play_clip();
	void next_clip();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

// animation_viewer.tscn: clips of the packs playing inside the test room.
class AnimationViewer : public Node3D {
	GDCLASS(AnimationViewer, Node3D)

	StringName boss_clip = "walking"; // walking, idle or sneak

protected:
	static void _bind_methods();

public:
	StringName get_boss_clip() const { return boss_clip; }
	void set_boss_clip(const StringName &p_clip) { boss_clip = p_clip; }
	void _ready() override;
};

} // namespace godot
