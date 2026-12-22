#include "human_avatar_native_internal.h"

namespace {
const double DEFAULT_TARGET_HAIRS = 170000;
const double HAIR_VISIBLE_RANGE = 30.0; // m from the camera beyond which the head hair is not drawn

// The hair's level of detail in the game: [share of the lab's 170,000 hairs, points cap per hair, width x, beard, wisps x]
struct HairLod {
	double share;
	int points;
	double width;
	bool beard;
	double wisps;
};
const HairLod HAIR_LODS[] = { { 1.0, 16, 1.0, true, 1.0 }, { 0.35, 8, 1.6, true, 0.6 }, { 0.1, 5, 3.0, false, 0.2 } };

// The skin shader darkens the scalp (where the hair grows) to the colour of the hair roots: the weights come with the hair mesh (the editor's _upload_scalp).
void upload_scalp(const Ref<ShaderMaterial> &p_skin, const Ref<ArrayMesh> &p_built, const Color &p_colour) {
	if (!p_built->has_meta("hair_scalp_weight")) {
		return;
	}
	const PackedFloat32Array weights = p_built->get_meta("hair_scalp_weight");
	const int width = 1024;
	const int height = (int)std::ceil((double)weights.size() / (double)width);
	PackedFloat32Array padded;
	padded.resize(width * height);
	padded.fill(0.0f);
	for (int i = 0; i < weights.size(); i++) {
		padded[i] = weights[i];
	}
	Ref<Image> image = Image::create_from_data(width, height, false, Image::FORMAT_RF, padded.to_byte_array());
	p_skin->set_shader_parameter("scalp_tex", ImageTexture::create_from_image(image));
	p_skin->set_shader_parameter("scalp_width", width);
	if (p_built->has_meta("hair_mouth")) {
		const Vector3 mouth = p_built->get_meta("hair_mouth");
		p_skin->set_shader_parameter("lip_info", mouth);
		p_skin->set_shader_parameter("has_lips", mouth != Vector3());
	}
	p_skin->set_shader_parameter("has_scalp", true);
	p_skin->set_shader_parameter("scalp_color", p_colour * 0.55f);
}

} // namespace

// One HumanHair build (the head hair and the beard together) from the saved style: the editor's own parameters (HumanBodyLab::rebuild_hair) at the
// game's level of detail, with the hair shader's saved colours. Returns {} for a character saved without a hair style (bald).
Dictionary HumanAvatar::_hair_params(const Dictionary &p_state, const String &p_gender, int p_hair_lod) {
	if (g_build_without_head_hair) {
		return Dictionary();
	}
	if (Variant(p_state.get("hair_style", Variant())).get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const int lod = CLAMP(p_hair_lod, 0, 2);
	const HairLod lod_row = HAIR_LODS[lod];
	Dictionary params = HumanHair::default_params();
	params["beard_length"] = 0.0;
	params["extras"] = 0.0;
	params["locks"] = 4200;
	const Dictionary style = p_state["hair_style"];
	const Array style_keys = style.keys();
	for (int i = 0; i < style_keys.size(); i++) {
		params[style_keys[i]] = style[style_keys[i]];
	}
	if (Variant(p_state.get("hair_zones", Variant())).get_type() == Variant::DICTIONARY && !Dictionary(p_state["hair_zones"]).is_empty()) {
		params["zones"] = Dictionary(p_state["hair_zones"]).duplicate(true);
	}
	params["eye_drop"] = HumanHair::default_params_for(p_gender)["eye_drop"];
	const double wet = p_state.get("wet", 0.0);
	params["wet"] = wet;
	double scalp_layer = p_state.get("scalp_layer", 1.0);
	if (lod > 0) {
		const int cap = lod_row.points;
		const int own = (int)params.get(StringName("points"), 0);
		params[StringName("points")] = own < 3 ? cap : std::min(own, cap);
		params[StringName("strand_width")] = (double)params.get(StringName("strand_width"), 0.0004) * lod_row.width;
		params[StringName("lock_share")] = std::pow(lod_row.share, 0.4);
		if (!lod_row.beard) {
			params[StringName("beard")] = 0.0;
		}
		params[StringName("wisps")] = (double)params.get(StringName("wisps"), 0.0) * lod_row.wisps;
		scalp_layer = std::fmax(scalp_layer, 1.0);
	}
	params[StringName("beard")] = (double)params.get(StringName("beard_length"), 0.0) > 0.00005 ? 1.0 : 0.0;
	if (p_gender == "Female") {
		params[StringName("beard")] = 0.0;
	}
	if (lod > 0 && !lod_row.beard) {
		params[StringName("beard")] = 0.0;
	}
	// hairs per lock: the editor learns it by rebuilding until the count meets the target; here the first estimate (real hairs = locks x share x strands x about 0.58)
	const int target = (int)p_state.get("target_hairs", (int)DEFAULT_TARGET_HAIRS);
	if ((int)params.get(StringName("strands"), 0) > 8) {
		const double locks = (double)params.get(StringName("locks"), 4200) * (double)params.get(StringName("lock_share"), 1.0);
		params[StringName("strands")] = CLAMP((int)std::round((double)target * lod_row.share / (std::fmax(locks, 1.0) * 0.58)), 3, 96);
	}
	params["scalp_layer_used"] = scalp_layer; // (not a hair parameter: carried to the material)
	return params;
}

// The hair's node: its mesh and material, from the grown arrays.
MeshInstance3D *HumanAvatar::_hair_piece(const Dictionary &p_state, const Dictionary &p_params, const Ref<ArrayMesh> &p_mesh, const Ref<ShaderMaterial> &p_skin) {
	const double scalp_layer = p_params.get("scalp_layer_used", 1.0);
	const double wet = p_state.get("wet", 0.0);
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(ResourceLoader::get_singleton()->load("res://shaders/human_hair.gdshader"));
	const Color colour = Variant(p_state.get("hair_color", Variant())).get_type() == Variant::COLOR ? Color(p_state["hair_color"]) : Color(0.15f, 0.09f, 0.05f);
	material->set_shader_parameter("hair_color", colour);
	material->set_shader_parameter("scalp_layer", scalp_layer);
	material->set_shader_parameter("density", (double)p_state.get("hair_density", 1.0));
	if (Variant(p_state.get("tip_color", Variant())).get_type() == Variant::COLOR) {
		material->set_shader_parameter("tip_color", p_state["tip_color"]);
	}
	material->set_shader_parameter("tip_mix", (double)p_state.get("tip_mix", 0.0));
	if (p_state.has("shine")) {
		material->set_shader_parameter("shine", (double)p_state["shine"]);
	}
	material->set_shader_parameter("wet", wet);
	material->set_shader_parameter("hair_grey", (double)p_state.get("hair_grey", 0.0));
	if ((double)p_state.get("beard_grey", 0.0) > 0.0) {
		material->set_shader_parameter("beard_grey", (double)p_state["beard_grey"]);
	}
	if ((double)p_state.get("beard_ginger", 0.0) > 0.0) {
		material->set_shader_parameter("beard_ginger", (double)p_state["beard_ginger"]);
	}
	material->set_shader_parameter("single_hairs", (int)p_params.get(StringName("strands"), 0) > 0);
	MeshInstance3D *piece = memnew(MeshInstance3D);
	piece->set_name("Hair");
	piece->set_mesh(p_mesh);
	piece->set_material_override(material);
	piece->set_visibility_range_end((float)HAIR_VISIBLE_RANGE); // (hair by distance: beyond this the head is bare; the skin already darkens under the hair, so a far head reads right)
	piece->set_visibility_range_end_margin(4.0f);
	piece->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_DISABLED);
	piece->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF); // (measured: the strands in the sun's shadow maps were ~40% of the hair's GPU cost)
	upload_scalp(p_skin, p_mesh, colour);
	return piece;
}

// ---------------------------------------------------------------------------------------------------------
// HairJob

void HumanAvatarHairJob::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_grow"), &HumanAvatarHairJob::_grow);
}

void HumanAvatarHairJob::setup(const Dictionary &p_state, const Dictionary &p_params, const Ref<ArrayMesh> &p_face_body, const Ref<ShaderMaterial> &p_skin, Skeleton3D *p_skeleton, const Transform3D &p_head_rest) {
	state = p_state;
	params = p_params;
	skin = p_skin;
	skeleton_id = p_skeleton != nullptr ? ObjectID(p_skeleton->get_instance_id()) : ObjectID();
	head_rest = p_head_rest;
	body = HumanHair::prepare(p_face_body); // (main thread: it reads the mesh)
	set_process(false);
}

void HumanAvatarHairJob::start() {
	task = WorkerThreadPool::get_singleton()->add_task(callable_mp(this, &HumanAvatarHairJob::_grow), false, "head hair");
	set_process(true);
}

// The worker uses this node: freed while it grows (the character was switched or removed), it waits for it first.
void HumanAvatarHairJob::_notification(int p_what) {
	if (p_what == NOTIFICATION_PREDELETE && task >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
		task = -1;
	}
}

void HumanAvatarHairJob::_grow() {
	built = HumanHair::build_arrays(body, params);
}

void HumanAvatarHairJob::_process(double p_delta) {
	if (task >= 0 && WorkerThreadPool::get_singleton()->is_task_completed(task)) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
		task = -1;
		_attach();
		queue_free();
	}
}

void HumanAvatarHairJob::finish_now() {
	_grow();
	_attach();
	queue_free();
}

void HumanAvatarHairJob::_attach() {
	Ref<ArrayMesh> mesh = HumanHair::make_mesh(built);
	built = Dictionary();
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(ObjectDB::get_instance(skeleton_id));
	if (mesh.is_null() || skeleton == nullptr) {
		return;
	}
	MeshInstance3D *piece = HumanAvatar::_hair_piece(state, params, mesh, skin);
	BoneAttachment3D *attachment = memnew(BoneAttachment3D);
	attachment->set_name("HairAttachment");
	attachment->set_bone_name(HEAD_BONE);
	skeleton->add_child(attachment);
	piece->set_transform(head_rest.affine_inverse()); // (the hair's vertices are in the skeleton's space as it was grown; the bone brings them along)
	attachment->add_child(piece);
	HumanAvatar::_lap("hair attached");
}
