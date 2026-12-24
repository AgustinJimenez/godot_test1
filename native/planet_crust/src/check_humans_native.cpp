#include "check_humans_native.h"

#include "character_store_native.h"
#include "hair_sway_native.h"
#include "human_avatar_native.h"
#include "human_body_hair_native.h"
#include "human_eyes_native.h"
#include "human_rig_native.h"
#include "lab_human_tools_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/thread.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

void wipe(const String &p_dir) {
	if (DirAccess::dir_exists_absolute(p_dir)) {
		for (const String &name : DirAccess::get_files_at(p_dir)) {
			DirAccess::remove_absolute(p_dir.path_join(name));
		}
		DirAccess::remove_absolute(p_dir);
	}
}

PackedStringArray names(const char *p_name) {
	PackedStringArray out;
	out.push_back(p_name);
	return out;
}

bool near(const Variant &p_value, double p_to) { return Math::is_equal_approx((double)p_value, p_to); }
bool named_keys(const Dictionary &p_values) { return !p_values.is_empty() && p_values.keys()[0].get_type() == Variant::STRING_NAME; }

Dictionary one(const Variant &p_key, const Variant &p_value) {
	Dictionary out;
	out[p_key] = p_value;
	return out;
}

double nearest_to(const Vector3 &p_from, const PackedVector3Array &p_points) {
	double best = INFINITY;
	const Vector3 *points = p_points.ptr();
	for (int64_t i = 0; i < p_points.size(); i++) {
		best = MIN(best, (double)p_from.distance_squared_to(points[i]));
	}
	return Math::sqrt(best);
}

} // namespace

// --- the stores ---

LabTask CharacterStoreCheck::play() {
	verdict = "CHARACTER_STORE_CHECK";
	const String dir = "user://character_store_check_tmp";
	wipe(dir);
	Dictionary state;
	state["gender"] = "Female";
	state["height"] = 0.4;
	state["different_eyes"] = true;
	state["eye_color"] = Color(0.1, 0.4, 0.7, 1.0);
	Dictionary face_values = one(StringName("nose_long"), 0.6);
	face_values[StringName("jaw_wide")] = 0.3;
	state["face_values"] = face_values;
	state["skin_values"] = one(StringName("skin_tone"), 0.7);
	Dictionary hair_style = one(StringName("length"), 0.2);
	hair_style[StringName("curl")] = 0.5;
	state["hair_style"] = hair_style;
	state["hair_zones"] = one("left_side", one(StringName("amount"), 0.0));
	state["hair_preset"] = "Long";
	check(CharacterStore::save_character(dir, "Ana", state) == OK, "save failed");
	check(CharacterStore::list_characters(dir) == names("Ana"), vformat("list: %s", CharacterStore::list_characters(dir)));
	const Dictionary back = CharacterStore::load_character(dir, "Ana");
	check(!back.is_empty(), "load returned nothing");
	if (!back.is_empty()) {
		check(back["gender"] == Variant("Female") && near(back["height"], 0.4) && back["different_eyes"] == Variant(true), vformat("plain values: %s", back));
		check(back["eye_color"].get_type() == Variant::COLOR && Color(back["eye_color"]).is_equal_approx(Color(0.1, 0.4, 0.7, 1.0)), vformat("colour: %s", back["eye_color"]));
		const Dictionary face = back["face_values"];
		check(face.has(StringName("nose_long")) && named_keys(face) && near(face[StringName("nose_long")], 0.6), vformat("face keys: %s", face));
		check(Dictionary(back["hair_style"]).has(StringName("curl")) && Dictionary(back["skin_values"]).has(StringName("skin_tone")), vformat("named dictionaries: %s", back));
		const Dictionary zone = Dictionary(back["hair_zones"]).get("left_side", Dictionary());
		check(zone.has(StringName("amount")) && named_keys(zone), vformat("zones: %s", back["hair_zones"]));
	}
	check(CharacterStore::load_character(dir, "Nobody").is_empty(), "a missing character loaded something");
	check(CharacterStore::delete_character(dir, "Ana") == OK && CharacterStore::list_characters(dir).is_empty(), vformat("delete left %s", CharacterStore::list_characters(dir)));
	wipe(dir);
	finish();
	co_return;
}

LabTask HairStyleStoreCheck::play() {
	verdict = "HAIR_STYLE_STORE_CHECK";
	const String dir = "user://hair_style_store_check_tmp";
	wipe(dir);
	Dictionary style = one(StringName("length"), 0.07);
	style[StringName("spike")] = 0.5;
	check(HairStyleStore::save_style(dir, "My mohawk", style, one("left_side", one(StringName("amount"), 0.0)), 0.2) == OK, "save_style failed");
	check(HairStyleStore::list_styles(dir) == names("My mohawk"), vformat("list_styles: %s", HairStyleStore::list_styles(dir)));
	const Dictionary loaded = HairStyleStore::load_style(dir, "My mohawk");
	check(!loaded.is_empty(), "load_style returned nothing");
	if (!loaded.is_empty()) {
		const Dictionary back = loaded["style"];
		check(back.has(StringName("length")) && named_keys(back), vformat("style keys are not StringName: %s", back));
		check(near(back[StringName("length")], 0.07) && near(back[StringName("spike")], 0.5), vformat("style values: %s", back));
		const Dictionary zone = Dictionary(loaded["zones"]).get("left_side", Dictionary());
		check(zone.has(StringName("amount")) && near(zone[StringName("amount")], 0.0), vformat("zones: %s", loaded["zones"]));
		check(near(loaded["wet"], 0.2), vformat("wet: %s", loaded["wet"]));
	}
	check(HairStyleStore::delete_style(dir, "My mohawk") == OK && HairStyleStore::list_styles(dir).is_empty(), vformat("delete_style left %s", HairStyleStore::list_styles(dir)));
	// a file from a later version with a setting this build does not know: it loads (the builder ignores unknown settings)
	{
		const Ref<FileAccess> file = FileAccess::open(dir + String("/Odd.json"), FileAccess::WRITE);
		file->store_string("{\"version\": 1, \"style\": {\"length\": 0.1}, \"zones\": {\"top\": {\"made_up\": 2}}, \"wet\": 0}");
	}
	const Dictionary odd = HairStyleStore::load_style(dir, "Odd");
	check(!odd.is_empty() && Dictionary(Dictionary(odd["zones"]).get("top", Dictionary())).has(StringName("made_up")), vformat("a style with an unknown setting did not load: %s", odd));
	check(HairStyleStore::load_style(dir, "Missing").is_empty(), "a missing style loaded something");
	// names: only letters, digits, space, - and _ reach the file name
	check(HairStyleStore::save_style(dir, "../Bad/name?", style, Dictionary(), 0.0) == OK && HairStyleStore::list_styles(dir).has("Badname"), vformat("a name with path characters: %s", HairStyleStore::list_styles(dir)));
	wipe(dir);
	finish();
	co_return;
}

// --- the avatar ---

LabTask HumanAvatarCheck::play() {
	verdict = "HUMAN_AVATAR_CHECK";
	Dictionary states;
	states["Male defaults"] = one("gender", "Male");
	states["Female defaults"] = one("gender", "Female");
	Dictionary female = one("gender", "Female");
	female["height"] = 0.5;
	female["weight"] = -0.4;
	female["muscle"] = 0.3;
	Dictionary face = one(StringName("eyes_big"), 0.8);
	face[StringName("head_narrow")] = 0.5;
	face[StringName("nose_wide")] = -0.5;
	female["face_values"] = face;
	Dictionary skin = one(StringName("skin_tone"), 0.8);
	skin[StringName("undertone")] = 0.3;
	female["skin_values"] = skin;
	female["eye_color"] = Color(0.2, 0.5, 0.3);
	female["brow_style"] = "_mf09";
	female["brow_color"] = Color(0.5, 0.3, 0.1);
	female["brow_density"] = 0.6;
	female["lash_length"] = 1.3;
	states["Female shaped"] = female;
	Dictionary male = one("gender", "Male");
	male["height"] = -0.6;
	male["weight"] = 0.7;
	male["muscle"] = 0.9;
	male["face_values"] = one(StringName("head_wide"), 0.9);
	male["brow_style"] = "_mf06";
	states["Male shaped"] = male;
	const Array labels = states.keys();
	for (int64_t s = 0; s < labels.size(); s++) {
		const String label = labels[s];
		const Dictionary shaped = states[label];
		const uint64_t started = Time::get_singleton()->get_ticks_msec();
		Node3D *avatar = HumanAvatar::build(shaped);
		UtilityFunctions::print("HUMAN_AVATAR_CHECK ", label, " built in ", Time::get_singleton()->get_ticks_msec() - started, " ms");
		if (avatar == nullptr) {
			check(false, vformat("%s: no avatar", label));
			continue;
		}
		check(avatar->find_children("*", "Skeleton3D", true, false).size() == 1, vformat("%s: %d skeletons", label, avatar->find_children("*", "Skeleton3D", true, false).size()));
		Skeleton3D *skeleton = lab_first<Skeleton3D>(avatar);
		check(skeleton->find_bone("mixamorig_Head") >= 0 && skeleton->find_bone("mixamorig_LeftFoot") >= 0, vformat("%s: the Mixamo bones are missing", label));
		const TypedArray<Node> meshes = avatar->find_children("*", "MeshInstance3D", true, false);
		PackedStringArray found;
		for (int64_t i = 0; i < meshes.size(); i++) {
			const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)meshes[i]);
			found.push_back(mesh->get_name());
			check(mesh->get_parent() == skeleton, vformat("%s: %s is not under the skeleton", label, mesh->get_name()));
			check(mesh->get_skin().is_valid(), vformat("%s: %s has no skin", label, mesh->get_name()));
		}
		check(meshes.size() == 5, vformat("%s: %d meshes (%s)", label, meshes.size(), String(", ").join(found)));
		for (const char *expected : { "Eyes", "Brows", "Lashes" }) {
			check(found.has(expected), vformat("%s: no %s", label, expected));
		}
		const Ref<ShaderMaterial> material = meshes.is_empty() ? Ref<ShaderMaterial>() : Ref<ShaderMaterial>(Object::cast_to<MeshInstance3D>((Object *)meshes[0])->get_material_override());
		check(material.is_valid(), vformat("%s: the first mesh (the body PlayerBody takes) has no skin shader", label));
		check(HumanAvatar::rig_of(avatar).is_valid(), vformat("%s: no HumanRig kept", label));
		if (shaped.has("skin_values") && material.is_valid()) {
			const Color colour = material->get_shader_parameter("skin_color");
			check(colour.r < 0.5, vformat("%s: the dark skin tone did not reach the shader (%s)", label, colour));
		}
		if (shaped.has("height")) {
			const int head = skeleton->find_bone("mixamorig_Head");
			Node3D *base = HumanAvatar::build(one("gender", shaped["gender"]));
			const double base_y = lab_first<Skeleton3D>(base)->get_bone_global_rest(head).origin.y;
			const double head_y = skeleton->get_bone_global_rest(head).origin.y;
			check((head_y > base_y) == ((double)shaped["height"] > 0.0) && Math::abs(head_y - base_y) > 0.05, vformat("%s: the skeleton did not follow the height (%.3f against %.3f)", label, head_y, base_y));
			memdelete(base);
		}
		memdelete(avatar);
	}
	// through the store
	const String dir = "user://avatar_check_characters";
	Dictionary saved = one("gender", "Female");
	saved["height"] = 0.2;
	saved["eye_color"] = Color(0.1, 0.2, 0.9);
	check(CharacterStore::save_character(dir, "check", saved) == OK, "the character did not save");
	Node3D *from_store = HumanAvatar::build_saved("check", dir);
	check(from_store != nullptr, "the saved character did not build");
	if (from_store != nullptr) {
		memdelete(from_store);
	}
	check(HumanAvatar::build_saved("no such character", dir) == nullptr, "a missing character built");
	CharacterStore::delete_character(dir, "check");
	finish();
	co_return;
}

// --- the eyes ---

namespace {

struct Eye {
	Vector3 centre;
	double radius;
};

// The eye on the +x side first (the vertex order of an imported glb is not the order it was made in: split by the side of the head).
std::vector<Eye> eyes_of(const Array &p_arrays) {
	const PackedVector3Array vertices = p_arrays[Mesh::ARRAY_VERTEX];
	std::vector<Eye> out;
	for (int eye = 0; eye < 2; eye++) {
		PackedVector3Array members;
		Vector3 sum;
		for (const Vector3 &v : vertices) {
			if ((v.x > 0.0) == (eye == 0)) {
				members.push_back(v);
				sum += v;
			}
		}
		const Vector3 centre = sum / (real_t)members.size();
		double radius = 0.0;
		for (const Vector3 &v : members) {
			radius += v.distance_to(centre);
		}
		out.push_back({ centre, radius / members.size() });
	}
	return out;
}

} // namespace

LabTask HumanEyesCheck::play() {
	verdict = "HUMAN_EYES_CHECK";
	for (const char *gender : { "Male", "Female" }) {
		const Ref<ArrayMesh> generated = HumanEyes::build_for(gender);
		if (generated.is_null()) {
			check(false, vformat("%s: no mesh", gender));
			continue;
		}
		const Array arrays = generated->surface_get_arrays(0);
		const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX], normals = arrays[Mesh::ARRAY_NORMAL];
		const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
		int inward = 0;
		for (int64_t t = 0; t < indices.size(); t += 3) {
			const Vector3 a = vertices[indices[t]];
			const Vector3 n = (vertices[indices[t + 1]] - a).cross(vertices[indices[t + 2]] - a);
			inward += n.dot(normals[indices[t]]) >= 0.0; // (Godot's front faces are clockwise: the cross product points inwards)
		}
		check(inward == 0, vformat("%s: %d triangles face inwards", gender, inward));
		UtilityFunctions::print("HUMAN_EYES_CHECK ", gender, " vertices ", vertices.size(), " shapes ", generated->get_blend_shape_count(), " mode ", (int)generated->get_blend_shape_mode());
		const String path = vformat("res://assets/models/humans/%s_eyes.glb", String(gender).to_lower());
		if (!ResourceLoader::get_singleton()->exists(path)) {
			continue;
		}
		MeshInstance3D *holder = lab_take_mesh(path);
		const Ref<ArrayMesh> stored = holder->get_mesh();
		memdelete(holder);
		double worst = 0.0;
		const TypedArray<Array> stored_shapes = stored->surface_get_blend_shape_arrays(0), generated_shapes = generated->surface_get_blend_shape_arrays(0);
		const std::vector<Eye> theirs = eyes_of(stored->surface_get_arrays(0)), ours = eyes_of(arrays);
		for (int eye = 0; eye < 2; eye++) {
			worst = MAX(worst, (double)theirs[eye].centre.distance_to(ours[eye].centre));
			worst = MAX(worst, Math::abs(theirs[eye].radius - ours[eye].radius));
		}
		check(stored->get_blend_shape_count() == generated->get_blend_shape_count(), vformat("%s: %d shapes against %d", gender, generated->get_blend_shape_count(), stored->get_blend_shape_count()));
		for (int s = 0; s < stored->get_blend_shape_count(); s++) {
			const StringName name = stored->get_blend_shape_name(s);
			int found = -1;
			for (int k = 0; k < generated->get_blend_shape_count(); k++) {
				if (generated->get_blend_shape_name(k) == name) {
					found = k;
				}
			}
			if (found < 0) {
				check(false, vformat("%s: shape %s missing", gender, name));
				continue;
			}
			const std::vector<Eye> a = eyes_of(stored_shapes[s]), b = eyes_of(generated_shapes[found]);
			for (int eye = 0; eye < 2; eye++) {
				const double centre = a[eye].centre.distance_to(b[eye].centre);
				const double d = MAX(centre, Math::abs(a[eye].radius - b[eye].radius));
				if (d > 0.0005) {
					UtilityFunctions::print("HUMAN_EYES_CHECK   ", gender, " ", name, " eye ", eye, " differs ", Math::snapped(d * 1e3, 0.01), " mm: centre ", centre * 1e3, " radius ", a[eye].radius * 1e3, " / ", b[eye].radius * 1e3);
				}
				worst = MAX(worst, d);
			}
		}
		UtilityFunctions::print("HUMAN_EYES_CHECK ", gender, " worst centre / radius difference to the stored glb (mm) ", Math::snapped(worst * 1e3, 0.01));
		// (height_tall, height_short, eyes_apart, eyes_close at FULL weight differ up to 1.2 mm in centre and 4 % in radius: the stored glbs do not follow the
		// make_eyes.py rule exactly there; every other shape is within 0.5 mm)
		check(worst <= 0.0015, vformat("%s: centres / radii differ up to %.2f mm (limit 1.5) from the stored eyes", gender, worst * 1e3));
	}
	finish();
	co_return;
}

// --- the body hair ---

LabTask HumanBodyHairCheck::play() {
	verdict = "HUMAN_BODY_HAIR_CHECK";
	MeshInstance3D *holder = lab_take_mesh("res://assets/models/humans/male_body.glb");
	const Ref<ArrayMesh> body = holder->get_mesh();
	memdelete(holder);
	const Ref<HumanHairBody> data = HumanHair::prepare(body);
	const Dictionary joints = lab_body_hair_joints("Male");
	check(joints.size() == 14, vformat("joints from the rig: %d of 14", joints.size()));
	Dictionary params = HumanBodyHair::default_params();
	params["joints"] = joints;
	// (a) no hair at amount 0
	params["amount"] = 0.0;
	const Dictionary none = HumanBodyHair::build_arrays(data, params);
	check((int)none.get("hairs", -1) == 0, vformat("amount 0 grows %s hairs", none.get("hairs", Variant())));
	// (b) every area at amount 1, and a sane total
	params["amount"] = 1.0;
	params["back"] = 1.0;
	const uint64_t started = Time::get_singleton()->get_ticks_msec();
	const Dictionary full = HumanBodyHair::build_arrays(data, params);
	const uint64_t build_ms = Time::get_singleton()->get_ticks_msec() - started;
	const Dictionary counts = full["area_hairs"];
	UtilityFunctions::print("HUMAN_BODY_HAIR_CHECK hairs ", full["hairs"], " ", counts, " vertices ", full["vertex_count"], " build ms ", build_ms);
	for (const char *area : { "chest", "belly", "back", "upper_arm", "forearm", "thigh", "shin", "armpit" }) {
		check((int)counts.get(area, 0) > 50, vformat("area %s has %s hairs at amount 1", area, counts.get(area, Variant())));
	}
	check((int)full["hairs"] > 10000 && (int)full["hairs"] <= 60000, vformat("total hairs %s (10,000 .. 60,000)", full["hairs"]));
	// (c) the chest at 0: no chest hair, the forearms unchanged
	Dictionary no_chest = params.duplicate();
	no_chest["chest"] = 0.0;
	const Dictionary left = HumanBodyHair::build_arrays(data, no_chest)["area_hairs"];
	check((int)left["chest"] < (int)counts["chest"] / 20, vformat("chest at 0 still grows %s chest hairs (of %s)", left["chest"], counts["chest"]));
	check((int)left["forearm"] > (int)counts["forearm"] / 2, vformat("chest at 0 took the forearms from %s to %s", counts["forearm"], left["forearm"]));
	// (d) the same settings, the same hair
	const PackedVector3Array hair = Array(full["arrays"])[Mesh::ARRAY_VERTEX];
	check(PackedVector3Array(Array(HumanBodyHair::build_arrays(data, params)["arrays"])[Mesh::ARRAY_VERTEX]) == hair, "two builds with the same settings differ");
	// (e) the roots: on the skin (within 4 cm of a body vertex: the size of the largest triangles), below the neck, not on the hands or the feet
	const PackedVector3Array body_vertices = body->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
	const double neck_y = Vector3(joints["neck"]).y;
	const PackedVector3Array roots = full["roots"];
	int off_skin = 0, on_head = 0, on_ends = 0;
	for (int64_t i = 0; i < roots.size(); i += 97) {
		off_skin += nearest_to(roots[i], body_vertices) > 0.04; // (the calf's triangles are large: a root there was measured 3.1 cm from the nearest corner)
		on_head += roots[i].y > neck_y;
		for (const char *end : { "wrist_l", "wrist_r", "ankle_l", "ankle_r" }) {
			on_ends += roots[i].distance_to(joints[end]) < 0.02;
		}
	}
	check(off_skin == 0, vformat("%d sampled roots are off the skin", off_skin));
	check(on_head == 0, vformat("%d sampled roots are above the neck joint", on_head));
	check(on_ends == 0, vformat("%d sampled roots sit on a wrist or an ankle", on_ends));
	// (f) the shapes: the hair has the body's hair shapes, and under weight_heavy its roots stay on the heavy body
	const Ref<ArrayMesh> mesh = HumanHair::make_mesh(full);
	Array shapes;
	for (int s = 0; s < mesh->get_blend_shape_count(); s++) {
		shapes.append(String(mesh->get_blend_shape_name(s)));
	}
	check(shapes.has("weight_heavy") && shapes.has("height_tall") && shapes.has("muscle_high"), vformat("hair shapes: %s", shapes));
	const int64_t heavy = shapes.find("weight_heavy");
	if (heavy >= 0) {
		const PackedVector3Array hair_heavy = Array(Array(full["blend_arrays"])[heavy])[Mesh::ARRAY_VERTEX];
		int body_index = -1;
		for (int s = 0; s < body->get_blend_shape_count(); s++) {
			if (body->get_blend_shape_name(s) == StringName("weight_heavy")) {
				body_index = s;
			}
		}
		PackedVector3Array body_heavy = Array(body->surface_get_blend_shape_arrays(0)[body_index])[Mesh::ARRAY_VERTEX];
		if (body->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_RELATIVE) {
			for (int64_t j = 0; j < body_heavy.size(); j++) {
				body_heavy[j] += body_vertices[j]; // (relative shapes hold offsets)
			}
		}
		double moved = 0.0;
		int off_heavy = 0;
		for (int64_t i = 0; i < hair.size(); i += 4999) {
			moved = MAX(moved, (double)hair[i].distance_to(hair_heavy[i]));
			off_heavy += nearest_to(hair_heavy[i], body_heavy) > 0.06; // (a hair vertex: the root's distance plus the hair's own length, up to 2.6 cm in the armpit)
		}
		check(moved > 0.01, vformat("the weight shape moves the hair at most %.4f m", moved));
		check(off_heavy == 0, vformat("%d sampled hair vertices leave the heavy body", off_heavy));
	}
	finish();
	co_return;
}

// --- the arms' contact ---

PackedByteArray HumanClothNativeCheck::work() { return HumanRig::skin_cloth_arms(HumanRig::prepare_cloth_arms(worker_data), worker_poses); }

LabTask HumanClothNativeCheck::play() {
	verdict = "HUMAN_CLOTH_NATIVE_CHECK";
	PackedVector3Array vertices, moved;
	PackedInt32Array bones, indices;
	PackedFloat32Array weights;
	const Vector3 POINTS[] = { Vector3(), Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 2, 0), Vector3(1, 2, 0), Vector3(0, 3, 0) };
	for (int i = 0; i < 6; i++) {
		vertices.push_back(POINTS[i]);
		moved.push_back(POINTS[i] + Vector3(0, 0, 1));
		indices.push_back(i);
		const int near_bones[4] = { 0, 1, 2, 0 }, far_bones[4] = { 2, 0, 0, 0 };
		const float near_weights[4] = { 0.5, 0.5, 0.0, 0.0 }, far_weights[4] = { 1.0, 0.0, 0.0, 0.0 };
		for (int k = 0; k < 4; k++) {
			bones.push_back(i < 3 ? near_bones[k] : far_bones[k]);
			weights.push_back(i < 3 ? near_weights[k] : far_weights[k]);
		}
	}
	Dictionary data;
	data["vertices"] = vertices;
	data["indices"] = indices;
	data["bones"] = bones;
	data["weights"] = weights;
	data["bind_poses"] = Array::make(Transform3D(), Transform3D(Basis(), Vector3(-0.5, 0, 0)), Transform3D());
	data["bind_to_bone"] = indices.slice(0, 3);
	data["bone_names"] = String("mixamorig_LeftArm,mixamorig_LeftForeArm,Hips").split(",");
	data["shape_vertices"] = Array::make(moved);
	PackedFloat32Array shape_weights;
	shape_weights.push_back(0.5);
	data["shape_weights"] = shape_weights;
	Dictionary prepared = HumanRig::prepare_cloth_arms(data);
	check(PackedInt32Array(prepared.get("indices", PackedInt32Array())).size() == 3, "retain the elbow triangle; exclude the torso");
	const Array poses = Array::make(Transform3D(Basis(), Vector3(1, 0, 0)), Transform3D(Basis(), Vector3(3.5, 0, 0)), Transform3D());
	const PackedByteArray packed = HumanRig::skin_cloth_arms(prepared, poses);
	check(packed.size() == 48, "one triangle of three vec4s");
	if (packed.size() == 48) {
		const PackedFloat32Array output = packed.to_float32_array();
		const Vector3 EXPECTED[] = { Vector3(2, 0, 0.5), Vector3(2, 1, 0.5), Vector3(3, 0, 0.5) };
		for (int i = 0; i < 3; i++) {
			check(lab_vec4(output, i).distance_to(EXPECTED[i]) < 0.00001, vformat("weighted binds, shape and outward order at vertex %d", i));
		}
	}
	worker_data = data;
	worker_poses = poses;
	Ref<Thread> thread;
	thread.instantiate();
	const Error error = thread->start(callable_mp(this, &HumanClothNativeCheck::work));
	check(error == OK, "start worker");
	if (error == OK) {
		check(PackedByteArray(thread->wait_to_finish()) == packed, "pure worker result");
	}
	PackedInt32Array wrong = indices.slice(0, 3);
	wrong[2] = 999;
	data["indices"] = wrong;
	check(HumanRig::prepare_cloth_arms(data).is_empty(), "reject invalid indices");
	check(HumanRig::skin_cloth_arms(Dictionary(), Array()).is_empty(), "empty input");
	prepared["indices"] = indices.slice(0, 2);
	check(HumanRig::skin_cloth_arms(prepared, poses).is_empty(), "reject partial triangles");
	finish();
	co_return;
}

// --- the hair's spring ---

LabTask HumanSwayCheck::play() {
	verdict = "HUMAN_SWAY_CHECK";
	Node3D *target = memnew(Node3D);
	MeshInstance3D *hair = memnew(MeshInstance3D);
	HairSway *sway = memnew(HairSway);
	add_child(target);
	add_child(hair);
	add_child(sway);
	sway->set_hair(hair);
	sway->set_target(target);
	const auto swing = [sway]() { return (double)sway->get_offset().length(); };
	co_await lab_physics_frames(this, 2);
	// 1. the character speeds up along the hair's +Z (forward): the hair lags behind it, toward -Z
	double speed = 0.0;
	Vector3 peak;
	for (int frame = 0; frame < 40; frame++) {
		speed += 0.25;
		target->set_position(target->get_position() + Vector3(0.0, 0.0, speed / 60.0));
		co_await lab_physics_frame(this);
		if (sway->get_offset().length() > peak.length()) {
			peak = sway->get_offset();
		}
	}
	check(peak.length() > 0.001, vformat("speeding up swung the hair only %.4f m", peak.length()));
	check(peak.z < 0.0, vformat("speeding up forward swung the hair to %+.4f in z, it should lag (negative)", peak.z));
	check(swing() <= sway->get_max_swing() + 1e-6, vformat("the offset %.4f passed max_swing", swing()));
	// 2. at rest again: the swing dies down
	co_await lab_physics_frames(this, 200);
	check(swing() < 0.002, vformat("the hair did not come back to rest (%.4f m)", swing()));
	// 3. a turn starts: a kick; the turn goes on at a steady rate: the hair settles (it used to be pushed all the time and pinned at max_swing above 1.4 rad/s)
	double kick_peak = 0.0, yaw = 0.0;
	for (int frame = 0; frame < 20; frame++) {
		yaw += 3.0 / 60.0;
		target->set_rotation(Vector3(0.0, yaw, 0.0));
		co_await lab_physics_frame(this);
		kick_peak = MAX(kick_peak, swing());
	}
	check(kick_peak > 0.004, vformat("the start of a turn kicked the hair only %.4f m", kick_peak));
	double steady_worst = 0.0;
	for (int frame = 0; frame < 120; frame++) {
		yaw += 3.0 / 60.0;
		target->set_rotation(Vector3(0.0, yaw, 0.0));
		co_await lab_physics_frame(this);
		if (frame > 60) {
			steady_worst = MAX(steady_worst, swing());
		}
	}
	check(steady_worst < sway->get_max_swing() * 0.25, vformat("a steady turn holds the hair at %.4f m (more than a quarter of max_swing)", steady_worst));
	co_await lab_physics_frames(this, 240);
	check(swing() < 0.002, vformat("the hair did not come back to rest after the turn (%.4f m)", swing()));
	// 4. a huge kick: the offset stops at max_swing and the hair is not stuck there afterwards
	sway->kick(Vector3(50.0, 0.0, 0.0));
	co_await lab_physics_frames(this, 2);
	check(swing() <= sway->get_max_swing() + 1e-6, vformat("a kick pushed the offset to %.4f, past max_swing", swing()));
	co_await lab_physics_frames(this, 120);
	check(swing() < 0.01, vformat("after a huge kick the hair is still at %.4f m (stuck on the stop)", swing()));
	// 5. the offset reaches the mesh instance's own uniform
	sway->kick(Vector3(0.0, 0.0, 2.0));
	co_await lab_physics_frames(this, 2);
	const Variant written = hair->get_instance_shader_parameter("sway");
	check(written.get_type() == Variant::VECTOR3 && Vector3(written).distance_to(sway->get_offset()) < 0.0001, vformat("the `sway` instance uniform is %s, the offset %s", written, sway->get_offset()));
	finish();
}

// --- the rig ---

LabTask HumanRigCheck::play() {
	verdict = "HUMAN_RIG_CHECK";
	co_await check_body("male");
	co_await check_body("female");
	finish();
}

LabTask HumanRigCheck::check_body(String p_gender) {
	static const char *const SHAPES[] = { "height_short", "height_tall", "weight_light", "weight_heavy", "muscle_low", "muscle_high" };
	const String scene_path = vformat("res://assets/models/humans/%s_rigged.glb", p_gender);
	Node *root = lab_scene(scene_path);
	add_child(root);
	Skeleton3D *skeleton = lab_first<Skeleton3D>(root);
	MeshInstance3D *mesh = lab_first<MeshInstance3D>(root);
	if (skeleton == nullptr || mesh == nullptr || mesh->get_skin().is_null()) {
		check(false, vformat("%s: no skeleton or skinned mesh in the rigged glb", p_gender));
		memdelete(root);
		co_return;
	}
	const Dictionary data = HumanRig::load_data(vformat("res://assets/models/humans/%s_rig.json", p_gender));
	check(!data.is_empty(), vformat("%s: the rig data did not load", p_gender));
	Ref<HumanRig> rig;
	rig.instantiate();
	check(rig->setup(skeleton, Array::make(mesh), data), vformat("%s: setup failed", p_gender));
	check(rig->get_base_error() < 0.001, vformat("%s: the skeleton is %.4f m off the rig data", p_gender, rig->get_base_error()));
	check(skeleton->get_bone_count() == 52 && rig->get_bone_count() == 52, vformat("%s: %d bones, 52 expected", p_gender, skeleton->get_bone_count()));
	const Ref<ArrayMesh> body = mesh->get_mesh();
	const Array arrays = body->surface_get_arrays(0);
	const PackedVector3Array base = arrays[Mesh::ARRAY_VERTEX];
	const TypedArray<Array> shapes = body->surface_get_blend_shape_arrays(0);
	const bool normalized = body->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_NORMALIZED;
	const int hips = skeleton->find_bone("mixamorig_Hips");
	const Vector3 base_hips = skeleton->get_bone_global_rest(hips).origin;
	{ // the skin is this rig's own: a second rig made from the same scene must not move this one's binds
		Node *other_root = lab_scene(scene_path);
		MeshInstance3D *other_mesh = lab_first<MeshInstance3D>(other_root);
		Ref<HumanRig> other;
		other.instantiate();
		other->setup(lab_first<Skeleton3D>(other_root), Array::make(other_mesh), data);
		check(other_mesh->get_skin() != mesh->get_skin(), vformat("%s: two rigs share one skin", p_gender));
		memdelete(other_root);
	}
	String line;
	for (int s = 0; s < 6; s++) {
		rig->apply(one(StringName(SHAPES[s]), 1.0));
		// the skin's bind poses are the inverse of the new global rests
		double worst_bind = 0.0;
		for (int b = 0; b < mesh->get_skin()->get_bind_count(); b++) {
			const int bone = skeleton->find_bone(mesh->get_skin()->get_bind_name(b));
			const Transform3D expected = skeleton->get_bone_global_rest(bone).affine_inverse();
			worst_bind = MAX(worst_bind, (double)(expected.origin - mesh->get_skin()->get_bind_pose(b).origin).length());
		}
		check(worst_bind < 0.0001, vformat("%s %s: a bind pose is %.5f m off the inverse of its bone's rest", p_gender, SHAPES[s], worst_bind));
		// the joints are inside the shaped body: the shaped vertices, this shape at weight 1
		PackedVector3Array shaped = Array(shapes[s])[Mesh::ARRAY_VERTEX];
		if (!normalized) {
			for (int64_t i = 0; i < shaped.size(); i++) {
				shaped[i] += base[i];
			}
		}
		double farthest = 0.0;
		for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
			farthest = MAX(farthest, nearest_to(skeleton->get_bone_global_rest(bone).origin, shaped));
		}
		line += vformat(" %s: joint %.3f m from the body, hips %+.3f;", SHAPES[s], farthest, skeleton->get_bone_global_rest(hips).origin.y - base_hips.y);
		check(farthest < 0.16, vformat("%s %s: a joint is %.3f m from the shaped body (the bones did not follow the shape)", p_gender, SHAPES[s], farthest));
	}
	rig->apply(Dictionary());
	check(skeleton->get_bone_global_rest(hips).origin.distance_to(base_hips) < 0.0001, vformat("%s: apply({}) did not go back to the base rig", p_gender));
	// a bone turned from the rest pose moves the vertices skinned to it, and only about as far as the arm is long
	skeleton->set_bone_pose_rotation(skeleton->find_bone("mixamorig_LeftArm"), Quaternion(Vector3(0, 0, -1), Math::deg_to_rad(60.0)));
	co_await lab_process_frame(this); // (the skeleton applies a pose at the end of the frame)
	std::vector<Transform3D> skinning;
	for (int b = 0; b < mesh->get_skin()->get_bind_count(); b++) {
		skinning.push_back(skeleton->get_bone_global_pose(skeleton->find_bone(mesh->get_skin()->get_bind_name(b))) * mesh->get_skin()->get_bind_pose(b));
	}
	const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
	const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
	const int64_t stride = bones.size() / base.size();
	int moved_far = 0, moved_wrong = 0;
	for (int64_t i = 0; i < base.size(); i += 7) {
		Vector3 skinned;
		for (int64_t k = 0; k < stride; k++) {
			if (weights[i * stride + k] > 0.0) {
				skinned += skinning[bones[i * stride + k]].xform(base[i]) * weights[i * stride + k];
			}
		}
		const double moved = skinned.distance_to(base[i]);
		moved_far += moved > 0.05;
		moved_wrong += moved > 0.9;
	}
	check(moved_far > 100, vformat("%s: turning the arm moved only %d vertices (the skin does not work)", p_gender, moved_far));
	check(moved_wrong == 0, vformat("%s: turning the arm threw %d vertices more than 0.9 m", p_gender, moved_wrong));
	// the underwear takes the body's weights (every vertex has bones and weights that add up to 1)
	MeshInstance3D *underwear = lab_take_mesh(vformat("res://assets/models/humans/%s_underwear.glb", p_gender));
	check(HumanRig::attach_skinned(underwear, mesh, skeleton), vformat("%s: attach_skinned failed", p_gender));
	const Array cloth = Ref<ArrayMesh>(underwear->get_mesh())->surface_get_arrays(0);
	const int64_t cloth_count = PackedVector3Array(cloth[Mesh::ARRAY_VERTEX]).size();
	const PackedFloat32Array cloth_weights = cloth[Mesh::ARRAY_WEIGHTS];
	const PackedInt32Array cloth_bones = cloth[Mesh::ARRAY_BONES];
	check(cloth_bones.size() == cloth_count * 4 && cloth_weights.size() == cloth_bones.size(), vformat("%s: the underwear has %d bone slots for %d vertices", p_gender, cloth_bones.size(), cloth_count));
	double worst_sum = 0.0;
	for (int64_t i = 0; i < cloth_count; i++) {
		worst_sum = MAX(worst_sum, Math::abs((double)cloth_weights[i * 4] + cloth_weights[i * 4 + 1] + cloth_weights[i * 4 + 2] + cloth_weights[i * 4 + 3] - 1.0));
	}
	check(worst_sum < 0.01, vformat("%s: underwear weights do not add up to 1 (off by %.3f)", p_gender, worst_sum));
	check(underwear->get_parent() == skeleton && underwear->get_skin().is_valid() && underwear->get_skin() != mesh->get_skin(), vformat("%s: the underwear is not under the skeleton with a skin of its own", p_gender));
	// the eyes follow the head bone rigidly
	MeshInstance3D *eyes = memnew(MeshInstance3D);
	eyes->set_mesh(HumanEyes::build_for(p_gender));
	check(HumanRig::attach_rigid(eyes, skeleton, "mixamorig_Head"), vformat("%s: attach_rigid failed", p_gender));
	const int head = skeleton->find_bone("mixamorig_Head");
	rig->apply(Dictionary());
	skeleton->reset_bone_poses();
	skeleton->set_bone_pose_rotation(head, skeleton->get_bone_rest(head).basis.get_rotation_quaternion() * Quaternion(Vector3(0, 1, 0), Math::deg_to_rad(40.0)));
	co_await lab_process_frame(this);
	const Transform3D head_move = skeleton->get_bone_global_pose(head) * eyes->get_skin()->get_bind_pose(0);
	const Ref<ArrayMesh> eyes_mesh = eyes->get_mesh();
	double eye_shift = 0.0;
	const PackedVector3Array eye_points = eyes_mesh->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
	for (const Vector3 &v : eye_points) {
		eye_shift = MAX(eye_shift, (double)head_move.xform(v).distance_to(v));
	}
	check(eye_shift > 0.02, vformat("%s: turning the head moved the eyes only %.3f m", p_gender, eye_shift));
	memdelete(underwear);
	// the eyes (and hair) are skinned meshes: Godot sizes them from the base vertices, so the box must hold every shape (at Height +1 the head is 0.42 m higher)
	const TypedArray<Array> eye_shapes = eyes_mesh->surface_get_blend_shape_arrays(0);
	double eye_top = -INFINITY;
	for (int64_t s = 0; s < eye_shapes.size(); s++) {
		const PackedVector3Array points = Array(eye_shapes[s])[Mesh::ARRAY_VERTEX];
		for (const Vector3 &p : points) {
			eye_top = MAX(eye_top, (double)p.y);
		}
	}
	const double box_top = eyes->get_custom_aabb().get_end().y;
	check(box_top >= eye_top - 0.001, vformat("%s: the eyes' custom box ends at %.3f, below the tall-shape top %.3f", p_gender, box_top, eye_top));
	memdelete(eyes);
	// a hair attached AFTER setup and apply is adopted: its bind poses follow the next apply (without adopt the head bone and its blend shape both moved it)
	rig->apply(Dictionary());
	skeleton->reset_bone_poses();
	rig->apply(one(StringName("height_tall"), 0.6));
	MeshInstance3D *hair = memnew(MeshInstance3D);
	const Ref<ArrayMesh> built = HumanHair::build(body, HumanHair::default_params_for(p_gender));
	hair->set_mesh(built);
	skeleton->add_child(hair);
	const auto has_custom = [](const Ref<ArrayMesh> &p_mesh) { return (((int64_t)p_mesh->surface_get_format(0) >> Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT) & Mesh::ARRAY_FORMAT_CUSTOM_MASK) != 0; };
	check(HumanRig::attach_rigid(hair, skeleton, "mixamorig_Head"), vformat("%s: attach_rigid of the hair failed", p_gender));
	// the rigged hair must still BE a mesh: it lost its surface when the CUSTOM0 format flag was not passed on ("Invalid array format for surface")
	const Ref<ArrayMesh> rigged = hair->get_mesh();
	check(rigged.is_valid() && rigged->get_surface_count() == 1, vformat("%s: the attached hair has %d surfaces", p_gender, rigged.is_valid() ? rigged->get_surface_count() : -1));
	if (rigged.is_valid() && rigged->get_surface_count() == 1) {
		check(rigged->surface_get_array_len(0) == built->surface_get_array_len(0), vformat("%s: the attached hair has other vertices", p_gender));
		check(has_custom(built) == has_custom(rigged), vformat("%s: the attached hair lost its CUSTOM0 channel", p_gender));
		const TypedArray<StringName> metas = built->get_meta_list();
		for (int64_t i = 0; i < metas.size(); i++) {
			check(rigged->has_meta(metas[i]), vformat("%s: the attached hair lost its meta %s", p_gender, metas[i]));
		}
	}
	check(rig->adopt(hair), vformat("%s: adopt failed", p_gender));
	rig->apply(one(StringName("height_tall"), 0.3));
	const double bind_error = (skeleton->get_bone_global_rest(head).affine_inverse().origin - hair->get_skin()->get_bind_pose(0).origin).length();
	check(bind_error < 0.0001, vformat("%s: an adopted hair's bind pose is %.4f m off after the next apply", p_gender, bind_error));
	// setup may be called again on a skeleton apply() has moved
	Ref<HumanRig> again;
	again.instantiate();
	check(again->setup(skeleton, Array::make(mesh), data), vformat("%s: setup again on a moved skeleton failed (base error %.4f)", p_gender, again->get_base_error()));
	memdelete(hair);
	UtilityFunctions::print(vformat("%s:%s %d vertices moved by a turned arm", p_gender, line, moved_far));
	memdelete(root);
}
