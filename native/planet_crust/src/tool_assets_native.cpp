// The tools that build assets (bark atlas, retargeted clips, scenes from Unreal clips) and the grip area editor.
#include "tool_nodes_native.h"

#include "game_items_native.h"
#include "humanoid_retargeter_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/resource_saver.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/sphere_shape3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

PackedStringArray user_args() {
	return OS::get_singleton()->get_cmdline_user_args();
}

Node *instantiate_scene(const String &p_path) {
	const Ref<PackedScene> packed = ResourceLoader::get_singleton()->load(p_path);
	if (packed.is_null()) {
		UtilityFunctions::push_error(vformat("Could not load as PackedScene: %s", p_path));
		return nullptr;
	}
	return packed->instantiate();
}

template <class T>
T *child(Node *p_root) {
	const TypedArray<Node> found = p_root->find_children("*", T::get_class_static(), true, false);
	return found.is_empty() ? nullptr : Object::cast_to<T>((Object *)found[0]);
}

// pairs: source bone -> canonical role
Dictionary role_map(std::initializer_list<std::pair<const char *, const char *>> p_pairs) {
	Dictionary out;
	for (const auto &pair : p_pairs) {
		out[StringName(pair.first)] = StringName(pair.second);
	}
	return out;
}

// SMPL-X source skeleton (GVHMR clips): body joints only, the SMPL-X fingers are not recovered by GVHMR.
Dictionary smplx_roles() {
	return role_map({ { "pelvis", "Hips" }, { "spine1", "Spine" }, { "spine2", "Spine1" }, { "spine3", "Spine2" }, { "neck", "Neck" }, { "head", "Head" },
			{ "left_collar", "LeftShoulder" }, { "left_shoulder", "LeftArm" }, { "left_elbow", "LeftForeArm" }, { "left_wrist", "LeftHand" }, { "right_collar", "RightShoulder" },
			{ "right_shoulder", "RightArm" }, { "right_elbow", "RightForeArm" }, { "right_wrist", "RightHand" }, { "left_hip", "LeftUpLeg" }, { "left_knee", "LeftLeg" },
			{ "left_ankle", "LeftFoot" }, { "left_foot", "LeftToeBase" }, { "right_hip", "RightUpLeg" }, { "right_knee", "RightLeg" }, { "right_ankle", "RightFoot" },
			{ "right_foot", "RightToeBase" } });
}

// The UE / ALS source names. A deliberate copy of PlayerBody.bone_map() without the fingertip leaves (that rig has none) and with "head" in lower case, as the
// exported ALS skeleton names it.
Dictionary als_roles() {
	Dictionary out = role_map({ { "pelvis", "Hips" }, { "spine_01", "Spine" }, { "spine_02", "Spine1" }, { "spine_03", "Spine2" }, { "neck_01", "Neck" }, { "head", "Head" } });
	const struct {
		const char *side, *role;
	} sides[] = { { "r", "Right" }, { "l", "Left" } };
	for (const auto &s : sides) {
		const String suffix = String("_") + String(s.side);
		const String role = s.role;
		auto put = [&out](const String &source, const String &target) { out[StringName(source)] = StringName(target); };
		put(String("clavicle") + suffix, role + String("Shoulder"));
		put(String("upperarm") + suffix, role + String("Arm"));
		put(String("lowerarm") + suffix, role + String("ForeArm"));
		put(String("hand") + suffix, role + String("Hand"));
		for (const char *finger : { "Index", "Middle", "Pinky", "Ring", "Thumb" }) {
			for (int joint = 1; joint <= 3; joint++) {
				put(String(finger).to_lower() + String("_0") + String::num_int64(joint) + suffix, role + String("Hand") + String(finger) + String::num_int64(joint));
			}
		}
	}
	for (const auto &s : sides) {
		const String suffix = String("_") + String(s.side);
		const String role = s.role;
		out[StringName(String("thigh") + suffix)] = StringName(role + String("UpLeg"));
		out[StringName(String("calf") + suffix)] = StringName(role + String("Leg"));
		out[StringName(String("foot") + suffix)] = StringName(role + String("Foot"));
		out[StringName(String("ball") + suffix)] = StringName(role + String("ToeBase"));
	}
	return out;
}

Ref<Animation> find_animation(AnimationPlayer *p_player, const String &p_name) {
	const TypedArray<StringName> libraries = p_player->get_animation_library_list();
	for (int64_t i = 0; i < libraries.size(); i++) {
		const Ref<AnimationLibrary> library = p_player->get_animation_library(libraries[i]);
		const TypedArray<StringName> names = library->get_animation_list();
		for (int64_t j = 0; j < names.size(); j++) {
			if (p_name.is_empty() || String(StringName(names[j])) == p_name) {
				return library->get_animation(names[j]);
			}
		}
	}
	return Ref<Animation>();
}

struct Loaded {
	Node *root = nullptr;
	Skeleton3D *skeleton = nullptr;
	Ref<Animation> animation;
	Dictionary humanoid_map;
};

bool load_skeleton(const String &p_path, Loaded &r_target) {
	r_target.root = instantiate_scene(p_path);
	if (r_target.root == nullptr) {
		return false;
	}
	r_target.skeleton = child<Skeleton3D>(r_target.root);
	if (r_target.skeleton == nullptr) {
		UtilityFunctions::push_error(vformat("Target model has no Skeleton3D: %s", p_path));
		memdelete(r_target.root);
		return false;
	}
	return true;
}

// The target character from its manifest (model_path and humanoid_map).
bool target_from_manifest(const String &p_path, Loaded &r_target) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		UtilityFunctions::push_error(vformat("Could not open target manifest: %s", p_path));
		return false;
	}
	const Variant parsed = JSON::parse_string(file->get_as_text());
	if (parsed.get_type() != Variant::DICTIONARY) {
		UtilityFunctions::push_error(vformat("Target manifest is not valid JSON: %s", p_path));
		return false;
	}
	const Dictionary manifest = parsed;
	const Dictionary humanoid_map = manifest.get("humanoid_map", Dictionary());
	const String model = manifest.get("model_path", "");
	if (humanoid_map.is_empty() || model.is_empty()) {
		UtilityFunctions::push_error(vformat("Target manifest has no humanoid_map/model_path: %s", p_path));
		return false;
	}
	if (!load_skeleton(model, r_target)) {
		return false;
	}
	r_target.humanoid_map = humanoid_map;
	return true;
}

// A model without a catalog entry: the bone map detected as PlayerBody does.
bool target_from_model(const String &p_path, Loaded &r_target) {
	if (!load_skeleton(p_path, r_target)) {
		return false;
	}
	const Variant prefix = HumanoidRetargeter::detect_bone_prefix(r_target.skeleton);
	r_target.humanoid_map = prefix.get_type() == Variant::NIL || String(prefix) == "B-" ? HumanoidRigMap::auto_map(r_target.skeleton) : HumanoidRigMap::full_map_from_prefix(r_target.skeleton, prefix);
	if (r_target.humanoid_map.is_empty()) {
		UtilityFunctions::push_error(vformat("Could not auto-detect a bone map for: %s", p_path));
		memdelete(r_target.root);
		return false;
	}
	return true;
}

bool load_source(const String &p_path, const String &p_animation, Loaded &r_source) {
	r_source.root = instantiate_scene(p_path);
	if (r_source.root == nullptr) {
		return false;
	}
	r_source.skeleton = child<Skeleton3D>(r_source.root);
	AnimationPlayer *player = child<AnimationPlayer>(r_source.root);
	if (r_source.skeleton == nullptr || player == nullptr) {
		UtilityFunctions::push_error(vformat("Source has no Skeleton3D/AnimationPlayer: %s", p_path));
		memdelete(r_source.root);
		return false;
	}
	r_source.animation = find_animation(player, p_animation);
	if (r_source.animation.is_null()) {
		UtilityFunctions::push_error(vformat("Could not find source animation '%s' in %s", p_animation, p_path));
		memdelete(r_source.root);
		return false;
	}
	return true;
}

void add_track(const Ref<Animation> &p_animation, Animation::TrackType p_type, const NodePath &p_path, const Array &p_keys, double p_length) {
	if (p_keys.is_empty()) {
		return;
	}
	const int track = p_animation->add_track(p_type);
	p_animation->track_set_path(track, p_path);
	const double step = p_length / (double)MAX((int64_t)p_keys.size() - 1, (int64_t)1);
	for (int64_t i = 0; i < p_keys.size(); i++) {
		const Array key = p_keys[i];
		Variant value;
		if (p_type == Animation::TYPE_ROTATION_3D) {
			value = Quaternion((real_t)(double)key[0], (real_t)(double)key[1], (real_t)(double)key[2], (real_t)(double)key[3]).normalized();
		} else {
			value = Vector3((real_t)(double)key[0], (real_t)(double)key[1], (real_t)(double)key[2]);
		}
		p_animation->track_insert_key(track, step * (double)i, value);
	}
}

Vector3 vector_of(const Variant &p_list) {
	const Array list = p_list;
	return Vector3((real_t)(double)list[0], (real_t)(double)list[1], (real_t)(double)list[2]);
}

void build_scene(const String &p_json, const String &p_scene) {
	const Dictionary data = JSON::parse_string(FileAccess::get_file_as_string(p_json));
	Node3D *root = memnew(Node3D);
	root->set_name(String(data["name"]));
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->set_name("Skeleton3D");
	root->add_child(skeleton);
	skeleton->set_owner(root);
	const Array bones = data["skeleton"];
	for (int64_t i = 0; i < bones.size(); i++) {
		skeleton->add_bone(String(((Dictionary)bones[i])["name"]));
	}
	for (int64_t i = 0; i < bones.size(); i++) {
		const Dictionary bone = bones[i];
		if ((int64_t)bone["parent"] >= 0) {
			skeleton->set_bone_parent(i, (int64_t)bone["parent"]);
		}
		const Array q = bone["rot"];
		const Quaternion rotation((real_t)(double)q[0], (real_t)(double)q[1], (real_t)(double)q[2], (real_t)(double)q[3]);
		skeleton->set_bone_rest(i, Transform3D(Basis(rotation).scaled(vector_of(bone["scale"])), vector_of(bone["pos"])));
	}
	skeleton->reset_bone_poses();
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length((double)data["length"]);
	animation->set_step(1.0 / 30.0);
	const Array tracks = data["tracks"];
	for (int64_t i = 0; i < tracks.size(); i++) {
		const Dictionary track = tracks[i];
		const String bone = String(track["bone"]);
		if (skeleton->find_bone(bone) < 0) {
			continue;
		}
		const NodePath path(String("Skeleton3D:") + bone);
		add_track(animation, Animation::TYPE_POSITION_3D, path, track["pos"], animation->get_length());
		add_track(animation, Animation::TYPE_ROTATION_3D, path, track["rot"], animation->get_length());
		add_track(animation, Animation::TYPE_SCALE_3D, path, track["scale"], animation->get_length());
	}
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation(StringName(String(data["name"])), animation);
	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("AnimationPlayer");
	root->add_child(player);
	player->set_owner(root);
	player->add_animation_library(StringName(), library);
	Ref<PackedScene> scene;
	scene.instantiate();
	scene->pack(root);
	const Error error = ResourceSaver::get_singleton()->save(scene, p_scene);
	UtilityFunctions::print("UASSET_BUILD ", p_scene, " tracks ", animation->get_track_count(), " length ", data["length"], " error ", (int)error);
	memdelete(root);
}

} // namespace

int ToolBuildBarkAtlas::run() {
	const int CELL = 1024;
	const double TARGET_LUMINANCE = 0.1;
	const PackedStringArray args = user_args();
	if (args.is_empty()) {
		UtilityFunctions::push_error("usage: -- <folder with the downloads> [--out=PNG] [--slots=a,b,...]");
		return 1;
	}
	const String folder = args[0];
	String out = "res://assets/textures/bark/bark_atlas.png";
	PackedStringArray slots = PackedStringArray({ "bark_willow_02", "pine_bark", "tree_bark_03", "trident_maple_bark", "palm_tree_bark", "japanese_cedar_bark" });
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--out=")) {
			out = args[i].trim_prefix("--out=");
		}
		if (args[i].begins_with("--slots=")) {
			slots = args[i].trim_prefix("--slots=").split(",");
		}
	}
	const Ref<Image> atlas = Image::create(CELL * 3, CELL * 2, false, Image::FORMAT_RGBA8);
	for (int slot = 0; slot < slots.size(); slot++) {
		const Ref<Image> colour = Image::load_from_file(vformat("%s/%s_diff.jpg", folder, slots[slot]));
		const Ref<Image> height = Image::load_from_file(vformat("%s/%s_disp.png", folder, slots[slot]));
		if (colour.is_null() || height.is_null()) {
			return 1;
		}
		colour->convert(Image::FORMAT_RGBA8);
		colour->resize(CELL, CELL, Image::INTERPOLATE_LANCZOS);
		height->convert(Image::FORMAT_L8);
		height->resize(CELL, CELL, Image::INTERPOLATE_LANCZOS);
		// the heights stretched to use the whole range (the photos' relief is low contrast)
		double low = 1.0;
		double high = 0.0;
		for (int y = 0; y < CELL; y++) {
			for (int x = 0; x < CELL; x++) {
				const double h = height->get_pixel(x, y).r;
				low = MIN(low, h);
				high = MAX(high, h);
			}
		}
		// the colours brought to a bark albedo (mean linear luminance about 0.1): a dark photo is lifted
		double sum = 0.0;
		for (int y = 0; y < CELL; y += 4) {
			for (int x = 0; x < CELL; x += 4) {
				const Color s = colour->get_pixel(x, y).srgb_to_linear();
				sum += 0.2126 * s.r + 0.7152 * s.g + 0.0722 * s.b;
			}
		}
		const double mean = sum / (double)(CELL / 4 * CELL / 4);
		const double gain = CLAMP(TARGET_LUMINANCE / MAX(mean, 0.001), 1.0, 2.6);
		UtilityFunctions::print(vformat("  mean luminance %.3f, gain %.2f", mean, gain));
		const double low_cut = Math::lerp(low, high, 0.02);
		const double high_cut = Math::lerp(low, high, 0.98);
		for (int y = 0; y < CELL; y++) {
			for (int x = 0; x < CELL; x++) {
				Color c = colour->get_pixel(x, y);
				c = (c.srgb_to_linear() * (float)gain).linear_to_srgb();
				const double span = MAX(high_cut - low_cut, 0.001);
				const double h = CLAMP(((double)height->get_pixel(x, y).r - low_cut) / span, 0.0, 1.0);
				colour->set_pixel(x, y, Color(c.r, c.g, c.b, (float)h));
			}
		}
		atlas->blit_rect(colour, Rect2i(0, 0, CELL, CELL), Vector2i((slot % 3) * CELL, (slot / 3) * CELL));
		UtilityFunctions::print(vformat("slot %d %s: height %.2f..%.2f", slot, slots[slot], low, high));
	}
	atlas->save_png(out);
	return 0;
}

int ToolRetargetCli::run() {
	Dictionary options;
	const PackedStringArray args = user_args();
	for (int i = 0; i < args.size(); i++) {
		if (args[i].contains("=")) {
			options[args[i].get_slice("=", 0)] = args[i].get_slice("=", 1);
		}
	}
	const bool has_manifest = options.has("target_manifest");
	if (has_manifest == options.has("target_model")) {
		UtilityFunctions::push_error("Pass exactly one of target_manifest= or target_model=");
		return 1;
	}
	PackedStringArray missing;
	for (const char *key : { "source", "output" }) {
		if (!options.has(key)) {
			missing.push_back(key);
		}
	}
	if (!missing.is_empty()) {
		UtilityFunctions::push_error(vformat("Missing required argument(s): %s", String(", ").join(missing)));
		return 1;
	}
	Loaded target;
	if (!(has_manifest ? target_from_manifest(options["target_manifest"], target) : target_from_model(options["target_model"], target))) {
		return 1;
	}
	Loaded source;
	if (!load_source(options["source"], options.get("source_anim", ""), source)) {
		memdelete(target.root);
		return 1;
	}
	const bool force_loop = String(options.get("force_loop", "false")) == "true";
	const bool additive = String(options.get("additive", "false")) == "true";
	// a Mixamo-style source ("<prefix>Hips") uses prefix + canonical role names: its map comes from the detected prefix
	const bool smplx = source.skeleton->find_bone("left_collar") >= 0;
	Dictionary roles = smplx ? smplx_roles() : als_roles();
	const Variant prefix = HumanoidRetargeter::detect_bone_prefix(source.skeleton);
	if (!smplx && prefix.get_type() == Variant::STRING && !String(prefix).is_empty()) {
		const Dictionary prefixed = HumanoidRetargeter::prefix_role_map(source.skeleton, prefix);
		if (!prefixed.is_empty()) {
			roles = prefixed;
			UtilityFunctions::print(vformat("[retarget_cli] source prefix '%s' -> %d bones", prefix, prefixed.size()));
		}
	}
	const Ref<HumanoidBoneMapConfig> config = HumanoidRetargeter::build_bone_map_config(roles, target.humanoid_map);
	const Ref<Animation> retargeted = additive ? HumanoidRetargeter::retarget_additive_clip(source.skeleton, source.animation, target.skeleton, config, force_loop)
											   : HumanoidRetargeter::retarget_clip(source.skeleton, source.animation, target.skeleton, config, force_loop);
	memdelete(source.root);
	memdelete(target.root);
	const String output = options["output"];
	const String folder = output.get_base_dir();
	if (!DirAccess::dir_exists_absolute(folder)) {
		DirAccess::make_dir_recursive_absolute(folder);
	}
	const Error saved = ResourceSaver::get_singleton()->save(retargeted, output);
	if (saved != OK) {
		UtilityFunctions::push_error(vformat("Could not save retargeted animation: %s", UtilityFunctions::error_string(saved)));
		return 1;
	}
	UtilityFunctions::print(vformat("RETARGET_OK: %s -> %s (length=%.3f tracks=%d)", options["source"], output, retargeted->get_length(), retargeted->get_track_count()));
	return 0;
}

int ToolBuildUassetScenes::run() {
	String source;
	String target;
	const PackedStringArray args = user_args();
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--in=")) {
			source = args[i].trim_prefix("--in=");
		} else if (args[i].begins_with("--out=")) {
			target = args[i].trim_prefix("--out=");
		}
	}
	if (source.is_empty() || target.is_empty()) {
		UtilityFunctions::push_error("usage: -- --in=DIR --out=DIR");
		return 1;
	}
	DirAccess::make_dir_recursive_absolute(target.begins_with("res://") ? ProjectSettings::get_singleton()->globalize_path(target) : target);
	const PackedStringArray files = DirAccess::get_files_at(source);
	for (int i = 0; i < files.size(); i++) {
		if (files[i].ends_with(".json")) {
			build_scene(source.path_join(files[i]), target.path_join(files[i].get_basename() + String(".scn")));
		}
	}
	return 0;
}

// ── the grip area editor ──

void GripAreaEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_item", "item"), &GripAreaEditor::set_item);
	ClassDB::bind_method(D_METHOD("get_item"), &GripAreaEditor::get_item);
	ClassDB::bind_method(D_METHOD("_load_item"), &GripAreaEditor::load_item);
	ClassDB::bind_method(D_METHOD("_save"), &GripAreaEditor::save);
	ClassDB::bind_method(D_METHOD("get_save_button"), &GripAreaEditor::get_save_button);
	ClassDB::bind_method(D_METHOD("get_reload_button"), &GripAreaEditor::get_reload_button);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "item", PROPERTY_HINT_RESOURCE_TYPE, "Item"), "set_item", "get_item");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "save_button", PROPERTY_HINT_TOOL_BUTTON, "Save grip area to item", PROPERTY_USAGE_EDITOR), "", "get_save_button");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "reload_button", PROPERTY_HINT_TOOL_BUTTON, "Reload from item", PROPERTY_USAGE_EDITOR), "", "get_reload_button");
}

Callable GripAreaEditor::get_save_button() const {
	return Callable(const_cast<GripAreaEditor *>(this), "_save");
}

Callable GripAreaEditor::get_reload_button() const {
	return Callable(const_cast<GripAreaEditor *>(this), "_load_item");
}

void GripAreaEditor::set_item(const Ref<Resource> &p_item) {
	item = p_item;
	if (is_inside_tree()) {
		load_item();
	}
}

void GripAreaEditor::_ready() {
	load_item();
}

void GripAreaEditor::load_item() {
	if (Node *old = Object::cast_to<Node>(ObjectDB::get_instance(model_id))) {
		old->queue_free();
		model_id = 0;
	}
	CollisionShape3D *area = Object::cast_to<CollisionShape3D>(area_node());
	const Ref<Item> current = item;
	if (current.is_null()) {
		return;
	}
	const Ref<PackedScene> world = current->get("world_scene");
	if (world.is_valid()) {
		Node3D *model = Object::cast_to<Node3D>(world->instantiate());
		add_child(model); // (no owner: shown, not saved in this scene)
		model_id = model->get_instance_id();
	}
	Ref<GripArea> grip = current->get("grip_area");
	if (grip.is_null()) {
		grip.instantiate();
	}
	area->set_transform(grip->get("transform"));
	const Ref<Shape3D> shape = grip->call("to_shape");
	area->set_shape(shape);
}

Node *GripAreaEditor::area_node() {
	CollisionShape3D *node = Object::cast_to<CollisionShape3D>(get_node_or_null(NodePath("GripArea")));
	if (node == nullptr) {
		node = memnew(CollisionShape3D);
		node->set_name("GripArea");
		add_child(node);
		if (Engine::get_singleton()->is_editor_hint() && is_inside_tree() && get_tree()->get_edited_scene_root() != nullptr) {
			node->set_owner(get_tree()->get_edited_scene_root()); // (in the scene tree, so it can be selected and dragged)
		}
	}
	node->set("debug_color", Color(0.1f, 0.9f, 0.3f, 0.5f));
	return node;
}

void GripAreaEditor::save() {
	const Ref<Item> current = item;
	if (current.is_null()) {
		UtilityFunctions::push_warning("grip area editor: no item");
		return;
	}
	CollisionShape3D *area = Object::cast_to<CollisionShape3D>(area_node());
	Ref<GripArea> grip = current->get("grip_area");
	if (grip.is_null()) {
		grip.instantiate();
	}
	const Basis node_basis = area->get_transform().basis;
	const Vector3 scale = node_basis.get_scale();
	// (a scaled node: the scale goes into the shape's sizes, the transform keeps only where and which way)
	grip->set("transform", Transform3D(node_basis.orthonormalized(), area->get_transform().origin));
	const Ref<Shape3D> shape = area->get_shape()->duplicate();
	const Ref<SphereShape3D> sphere = shape;
	const Ref<CapsuleShape3D> capsule = shape;
	const Ref<BoxShape3D> box = shape;
	if (sphere.is_valid()) {
		sphere->set_radius(sphere->get_radius() * MAX(scale.x, MAX(scale.y, scale.z)));
	} else if (capsule.is_valid()) {
		capsule->set_radius(capsule->get_radius() * MAX(scale.x, scale.z));
		capsule->set_height(capsule->get_height() * scale.y);
	} else if (box.is_valid()) {
		box->set_size(box->get_size() * scale);
	}
	grip->from_shape(shape);
	current->set("grip_area", grip);
	const Error error = ResourceSaver::get_singleton()->save(current, current->get_path());
	UtilityFunctions::print(vformat("grip area editor: saved %s (%s)", current->get_path(), UtilityFunctions::error_string(error)));
}
