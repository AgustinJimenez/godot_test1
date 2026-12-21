#pragma once

// actors/player/foot_ik_v2/foot_ik_v2_install.gd in native code: puts Foot IK v2 on a Player's skeleton (the foot IK of the game). PlayerBody calls it every
// time it builds a character; calling it again on the same skeleton returns the node that is already there.

#include <godot_cpp/classes/ref_counted.hpp>

namespace godot {

class Node;
class Skeleton3D;
class FootIKV2Modifier;

class FootIKV2InstallNative : public RefCounted {
	GDCLASS(FootIKV2InstallNative, RefCounted)

protected:
	static void _bind_methods();

public:
	static FootIKV2Modifier *install(Node *p_body, Skeleton3D *p_skeleton);
};

} // namespace godot
