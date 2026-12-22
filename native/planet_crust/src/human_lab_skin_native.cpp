#include "human_lab_skin_native.h"

#include "cloth_setup_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

using namespace godot;

namespace {

const char *FACE_FRAME_PARAMS[] = { "has_face", "face_nose", "has_nipples", "nipples", "has_mouth", "mouth_y", "face_top", "face_chin" };
// The Monk Skin Tone scale (Google, CC-BY 4.0), a little redder than the swatches.
const char *SKIN_TONES[] = { "#f6ede4", "#f3e7db", "#f7ead0", "#eadaba", "#d7bd96", "#a07e56", "#825c43", "#604134", "#3a312a", "#292420" };
const int SKIN_TONE_STEPS = 10;

void compute_face_frame(const Ref<ShaderMaterial> &p_skin, const Ref<Mesh> &p_mesh) {
	if (p_mesh.is_null() || p_mesh->get_surface_count() == 0) {
		return;
	}
	const PackedVector3Array packed = p_mesh->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
	const Vector3 *vertices = packed.ptr();
	const int64_t count = packed.size();
	double top = -INFINITY;
	for (int64_t i = 0; i < count; i++) {
		top = std::max(top, (double)vertices[i].y);
	}
	Vector3 nose(0.0f, 0.0f, -INFINITY);
	for (int64_t i = 0; i < count; i++) {
		const Vector3 p = vertices[i];
		if (p.y > top - 0.25 && std::abs((double)p.x) < 0.006 && p.z > nose.z) {
			nose = p;
		}
	}
	if (std::isinf(nose.z)) {
		p_skin->set_shader_parameter("has_face", false); // (no vertex on the middle line near the face: no zones rather than NaN)
		return;
	}
	double chin_y = nose.y;
	for (int64_t i = 0; i < count; i++) {
		const Vector3 p = vertices[i];
		if (std::abs((double)p.x) < 0.006 && p.y > top - 0.27 && p.z > nose.z - 0.045) {
			chin_y = std::min(chin_y, (double)p.y);
		}
	}
	p_skin->set_shader_parameter("face_nose", nose);
	// the nipples: the most forward point of each side of the chest (15-30 cm below the chin, 5-14 cm out from the middle)
	Vector3 nipples[2] = { Vector3(0.0f, 0.0f, -INFINITY), Vector3(0.0f, 0.0f, -INFINITY) };
	for (int64_t i = 0; i < count; i++) {
		const Vector3 p = vertices[i];
		if (p.y < chin_y - 0.15 && p.y > chin_y - 0.3 && std::abs((double)p.x) > 0.05 && std::abs((double)p.x) < 0.14) {
			const int side = p.x > 0.0f ? 0 : 1;
			if (p.z > nipples[side].z) {
				nipples[side] = p;
			}
		}
	}
	PackedVector3Array both;
	both.push_back(nipples[0]);
	both.push_back(nipples[1]);
	p_skin->set_shader_parameter("has_nipples", !std::isinf(nipples[0].z) && !std::isinf(nipples[1].z));
	p_skin->set_shader_parameter("nipples", both);
	// the mouth line: on the middle line, the deepest point of the profile below the upper lip's most forward point (walking down in 1 mm steps until the profile
	// comes forward again: the lower lip); a step far deeper than both its neighbours is the inside of the mouth and is skipped
	std::map<int, double> front; // mm below the nose tip -> the most forward z there
	for (int64_t i = 0; i < count; i++) {
		const Vector3 p = vertices[i];
		if (std::abs((double)p.x) < 0.004 && p.y < nose.y - 0.015 && p.y > nose.y - 0.05) {
			const int step = (int)std::round(((double)nose.y - (double)p.y) * 1000.0);
			const auto found = front.find(step);
			front[step] = std::max(found == front.end() ? -INFINITY : found->second, (double)p.z);
		}
	}
	int upper = -1;
	for (int step = 18; step < 36; step++) {
		if (front.count(step) && (upper < 0 || front[step] > front[upper])) {
			upper = step;
		}
	}
	int mouth = -1;
	if (upper >= 0) {
		double best = INFINITY;
		for (int step = upper + 1; step < 50; step++) {
			if (!front.count(step)) {
				continue;
			}
			const double z = front[step];
			const double before = front.count(step - 1) ? front[step - 1] : z;
			const double after = front.count(step + 1) ? front[step + 1] : z;
			if (z < std::max(before, after) - 0.004) {
				continue; // (the inside of the mouth)
			}
			if (z < best) {
				best = z;
				mouth = step;
			} else if (z > best + 0.0005) {
				break; // (the lower lip: the profile comes forward again)
			}
		}
	}
	p_skin->set_shader_parameter("has_mouth", mouth >= 0);
	if (mouth >= 0) {
		p_skin->set_shader_parameter("mouth_y", (double)nose.y - (double)mouth * 0.001);
	}
	p_skin->set_shader_parameter("face_top", top);
	p_skin->set_shader_parameter("face_chin", chin_y);
	p_skin->set_shader_parameter("has_face", true);
}

Vector3 vector_of(const Array &p_values) {
	return Vector3((real_t)(double)p_values[0], (real_t)(double)p_values[1], (real_t)(double)p_values[2]);
}

// The rig file's bone positions, moved by the shapes the body shows now.
struct Joints {
	Array bones, heads, tails;
	Dictionary shapes;
	std::vector<std::pair<String, double>> weights;

	Vector3 at(const String &p_bone, const String &p_end = "head") const {
		const int64_t i = bones.find(String("mixamorig:") + p_bone);
		if (i < 0) {
			return Vector3();
		}
		Vector3 point = vector_of((p_end == "head" ? heads : tails)[i]);
		for (const auto &weight : weights) {
			const Array moves = ((Dictionary)shapes[weight.first])[p_end];
			point += vector_of(moves[i]) * (real_t)weight.second;
		}
		return point;
	}
};

} // namespace

void HumanLabSkin::_bind_methods() {
	const StringName cls = "HumanLabSkin";
	ClassDB::bind_static_method(cls, D_METHOD("set_face_frame", "skin", "mesh"), &HumanLabSkin::set_face_frame);
	ClassDB::bind_static_method(cls, D_METHOD("set_joints", "skin", "body", "gender", "garment_materials", "rig_cache"), &HumanLabSkin::set_joints);
	ClassDB::bind_static_method(cls, D_METHOD("set_eye_centre", "skin", "mesh"), &HumanLabSkin::set_eye_centre);
	ClassDB::bind_static_method(cls, D_METHOD("apply_skin_tone", "skin", "skin_values"), &HumanLabSkin::apply_skin_tone);
	ClassDB::bind_static_method(cls, D_METHOD("choose_skin", "skin", "file_name"), &HumanLabSkin::choose_skin);
}

// The walk over every vertex took ~75 ms of each gender switch: once per mesh.
void HumanLabSkin::set_face_frame(const Ref<ShaderMaterial> &p_skin, const Ref<Mesh> &p_mesh) {
	if (p_mesh.is_null()) {
		return;
	}
	if (p_mesh->has_meta("lab_face_frame")) {
		const Dictionary saved = p_mesh->get_meta("lab_face_frame");
		const Array keys = saved.keys();
		for (int64_t i = 0; i < keys.size(); i++) {
			p_skin->set_shader_parameter(keys[i], saved[keys[i]]);
		}
		return;
	}
	compute_face_frame(p_skin, p_mesh);
	Dictionary values;
	for (const char *name : FACE_FRAME_PARAMS) {
		values[StringName(name)] = p_skin->get_shader_parameter(name);
	}
	p_mesh->set_meta("lab_face_frame", values);
}

void HumanLabSkin::set_joints(const Ref<ShaderMaterial> &p_skin, MeshInstance3D *p_body, const String &p_gender, const Array &p_garment_materials, Dictionary p_rig_cache) {
	const String path = String("res://assets/models/humans/") + p_gender.to_lower() + String("_rig.json");
	if (!FileAccess::file_exists(path)) {
		return;
	}
	if (!p_rig_cache.has(path)) {
		p_rig_cache[path] = JSON::parse_string(FileAccess::get_file_as_string(path));
	}
	const Variant parsed = p_rig_cache[path];
	if (parsed.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary rig = parsed;
	Joints joint;
	joint.bones = rig["bones"];
	joint.heads = rig["head"];
	joint.tails = rig["tail"];
	joint.shapes = rig.get("shapes", Dictionary());
	const Ref<ArrayMesh> base = p_body->get_mesh();
	for (int index = 0; index < base->get_blend_shape_count(); index++) {
		const String name = base->get_blend_shape_name(index);
		if (joint.shapes.has(name)) {
			joint.weights.emplace_back(name, (double)p_body->get_blend_shape_value(index));
		}
	}
	p_skin->set_shader_parameter("knee_l", joint.at("LeftLeg"));
	p_skin->set_shader_parameter("knee_r", joint.at("RightLeg"));
	for (int64_t c = 0; c < p_garment_materials.size(); c++) {
		const Ref<ShaderMaterial> cloth = p_garment_materials[c];
		if (cloth.is_null()) {
			continue;
		}
		cloth->set_shader_parameter("elbow_l", joint.at("LeftForeArm"));
		cloth->set_shader_parameter("elbow_r", joint.at("RightForeArm"));
		cloth->set_shader_parameter("knee_l", joint.at("LeftLeg"));
		cloth->set_shader_parameter("knee_r", joint.at("RightLeg"));
		cloth->set_shader_parameter("has_joints", true);
		// the bend wrinkles: each limb's direction through its joint, and how bent it is (the rest pose's own bend)
		const char *limbs[][5] = { { "elbow", "l", "LeftArm", "LeftForeArm", "LeftHand" }, { "elbow", "r", "RightArm", "RightForeArm", "RightHand" },
			{ "knee", "l", "LeftUpLeg", "LeftLeg", "LeftFoot" }, { "knee", "r", "RightUpLeg", "RightLeg", "RightFoot" } };
		for (const auto &limb : limbs) {
			const Array bend = ClothSetup::limb_bend(joint.at(limb[2]), joint.at(limb[3]), joint.at(limb[4]));
			cloth->set_shader_parameter(StringName(String(limb[0]) + String("_axis_") + String(limb[1])), bend[0]);
			cloth->set_shader_parameter(StringName(String(limb[0]) + String("_bend_") + String(limb[1])), bend[1]);
		}
	}
	p_skin->set_shader_parameter("elbow_l", joint.at("LeftForeArm"));
	p_skin->set_shader_parameter("elbow_r", joint.at("RightForeArm"));
	PackedVector3Array knuckles;
	for (const char *hand : { "Left", "Right" }) {
		for (const char *finger : { "Index", "Middle", "Ring", "Pinky" }) {
			knuckles.push_back(joint.at(String(hand) + String("Hand") + String(finger) + String("1")));
		}
	}
	p_skin->set_shader_parameter("knuckles", knuckles);
	// fingernails: the back of each hand is the normal of the plane through the wrist and the index and little finger knuckles, on the side away from the body;
	// a nail is centred just behind the fingertip and a few millimetres toward the back of the finger
	PackedVector3Array nails;
	PackedVector3Array nail_backs;
	for (const char *hand : { "Left", "Right" }) {
		const String prefix = String(hand) + String("Hand");
		const Vector3 wrist = joint.at(prefix);
		const Vector3 index = joint.at(prefix + String("Index1"));
		const Vector3 pinky = joint.at(prefix + String("Pinky1"));
		Vector3 back = (index - wrist).cross(pinky - wrist).normalized();
		if (back.x * wrist.x < 0.0f) {
			back = -back; // (the palms face the thighs in the rest pose: the back of a hand faces away from the body)
		}
		for (const char *finger : { "Thumb", "Index", "Middle", "Ring", "Pinky" }) {
			const Vector3 tip = joint.at(prefix + String(finger) + String("3"), "tail");
			const Vector3 last = joint.at(prefix + String(finger) + String("3"));
			const Vector3 along = (tip - last).normalized();
			Vector3 nail_back = back;
			if (String(finger) == "Thumb") {
				// (the thumb is turned: its pad faces the index finger, its nail away from it)
				const Vector3 away = tip - index;
				nail_back = (away - along * away.dot(along)).normalized();
			}
			nail_back = (nail_back - along * nail_back.dot(along)).normalized();
			nails.push_back(tip - along * 0.0065f + nail_back * 0.005f);
			nail_backs.push_back(nail_back);
		}
	}
	p_skin->set_shader_parameter("nails", nails);
	PackedVector3Array pits;
	for (const char *side : { "Left", "Right" }) {
		const Vector3 shoulder = joint.at(String(side) + String("Arm"));
		const float sign = shoulder.x > 0.0f ? 1.0f : (shoulder.x < 0.0f ? -1.0f : 0.0f);
		pits.push_back(shoulder + Vector3(-sign * 0.025f, -0.055f, -0.005f)); // (the hollow: below the joint and toward the body)
	}
	p_skin->set_shader_parameter("armpits", pits);
	p_skin->set_shader_parameter("has_armpits", true);
	PackedVector3Array wrists;
	wrists.push_back(joint.at("LeftHand"));
	wrists.push_back(joint.at("RightHand"));
	p_skin->set_shader_parameter("wrists", wrists);
	PackedVector3Array mids;
	mids.push_back(joint.at("LeftHandMiddle1"));
	mids.push_back(joint.at("RightHandMiddle1"));
	p_skin->set_shader_parameter("hand_mids", mids);
	p_skin->set_shader_parameter("nail_backs", nail_backs);
	p_skin->set_shader_parameter("has_joints", true);
}

void HumanLabSkin::set_eye_centre(const Ref<ShaderMaterial> &p_skin, const Ref<Mesh> &p_mesh) {
	if (p_mesh.is_null() || p_mesh->get_surface_count() == 0) {
		return;
	}
	const PackedVector3Array vertices = p_mesh->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
	Vector3 centre;
	int64_t count = 0;
	for (int64_t i = 0; i < vertices.size(); i++) {
		if (vertices[i].x > 0.0f) {
			centre += vertices[i];
			count++;
		}
	}
	if (count > 0) {
		p_skin->set_shader_parameter("face_eye", centre / (real_t)count);
		p_skin->set_shader_parameter("has_eye", true);
	}
}

void HumanLabSkin::apply_skin_tone(const Ref<ShaderMaterial> &p_skin, const Dictionary &p_skin_values) {
	const double tone = CLAMP((double)p_skin_values.get(StringName("skin_tone"), 0.45), 0.0, 1.0) * (double)(SKIN_TONE_STEPS - 1);
	const int i = std::min((int)tone, SKIN_TONE_STEPS - 2);
	Color c = Color::html(SKIN_TONES[i]).lerp(Color::html(SKIN_TONES[i + 1]), (float)(tone - (double)i));
	// (the swatches are a little grey-yellow as albedo: blood under the skin makes it warmer, the more so the darker; the lightest are a little dimmed)
	const double f = tone / (double)(SKIN_TONE_STEPS - 1);
	c = Color((float)(c.r * (1.03 + 0.14 * f)), (float)(c.g * (0.90 - 0.02 * f)), (float)(c.b * (0.84 - 0.10 * f))) * (float)(0.88 + (1.0 - 0.88) * f);
	const double under = CLAMP((double)p_skin_values.get(StringName("undertone"), 0.0), -1.0, 1.0);
	if (under < 0.0) {
		c = Color((float)(c.r * (1.0 - 0.03 * under)), (float)(c.g * (1.0 + 0.05 * under)), (float)(c.b * (1.0 - 0.02 * under))); // pink: redder, bluer, less green
	} else {
		c = Color((float)(c.r * (1.0 - 0.03 * under)), (float)(c.g * (1.0 + 0.03 * under)), (float)(c.b * (1.0 - 0.08 * under))); // olive: greener, less red and blue
	}
	p_skin->set_shader_parameter("skin_color", c);
}

void HumanLabSkin::choose_skin(const Ref<ShaderMaterial> &p_skin, const String &p_file_name) {
	if (p_skin.is_null()) {
		return;
	}
	if (p_file_name.is_empty()) {
		p_skin->set_shader_parameter("has_skin_tex", false);
		p_skin->set_shader_parameter("has_skin_normal", false);
		p_skin->set_shader_parameter("has_skin_spec", false);
		return;
	}
	ResourceLoader *loader = ResourceLoader::get_singleton();
	const String base = String("res://assets/models/humans/skins/") + p_file_name;
	const Ref<Texture2D> texture = loader->load(base + String(".jpg"));
	if (texture.is_null()) {
		UtilityFunctions::push_warning(String("skin not found: ") + p_file_name);
		return;
	}
	p_skin->set_shader_parameter("skin_tex", texture);
	p_skin->set_shader_parameter("has_skin_tex", true);
	// the optional maps of the same skin (only the Mindfront skins ship them)
	const String normal_path = base + String("_n.png");
	const String spec_path = base + String("_s.jpg");
	const bool has_normal = loader->exists(normal_path);
	const bool has_spec = loader->exists(spec_path);
	p_skin->set_shader_parameter("has_skin_normal", has_normal);
	p_skin->set_shader_parameter("has_skin_spec", has_spec);
	if (has_normal) {
		p_skin->set_shader_parameter("skin_normal", loader->load(normal_path));
	}
	if (has_spec) {
		p_skin->set_shader_parameter("skin_spec", loader->load(spec_path));
	}
}
