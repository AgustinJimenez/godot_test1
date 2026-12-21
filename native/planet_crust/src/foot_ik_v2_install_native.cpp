#include "foot_ik_v2_install_native.h"

#include "foot_ik_modifier_native.h"

#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

void FootIKV2InstallNative::_bind_methods() {
	ClassDB::bind_static_method("FootIKV2InstallNative", D_METHOD("install", "body", "skeleton"), &FootIKV2InstallNative::install);
}

FootIKV2Modifier *FootIKV2InstallNative::install(Node *p_body, Skeleton3D *p_skeleton) {
	if (p_skeleton == nullptr) {
		return nullptr;
	}
	FootIKV2Modifier *existing = Object::cast_to<FootIKV2Modifier>(p_skeleton->get_node_or_null(NodePath("FootIKV2")));
	if (existing != nullptr) {
		return existing;
	}
	FootIKV2Modifier *v2 = memnew(FootIKV2Modifier);
	v2->set_name("FootIKV2");
	v2->set("player_body", p_body);
	p_skeleton->add_child(v2); // last, so it corrects the pose every other modifier produced
	return v2;
}
