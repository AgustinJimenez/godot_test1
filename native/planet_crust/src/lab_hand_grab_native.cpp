#include "lab_hand_grab_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {
constexpr int SETTLE = 300; // frames the hand needs to reach the carry pose
constexpr int VIEW_FRAMES = 6;
constexpr double SKIN_MIN = -0.002; // m: the hand's skin may be this far into the item (soft skin compresses a little)
constexpr double SKIN_TOUCH = 0.010; // m: each finger's skin must be this close to the item at its nearest vertex
constexpr double BODY_MIN = -0.003; // m: a carried item may be this far into a leg or the torso (the cloth is soft)
constexpr double GRIP_AREA_MARGIN = 0.006; // m: a touch this far outside the item's grip area still counts as in it
constexpr double GRIP_AREA_SHARE = 0.8; // of the touches
constexpr double GRIP_TOUCH = 0.002; // m from the item's triangles
constexpr double FLEXION_MAX[3] = { 100.0, 115.0, 90.0 }; // deg a human finger bends at the knuckle (the little one 105), the middle and the end joint

struct View {
	const char *name;
	Vector3 from; // zero: placed by the hand's own directions
};
const View VIEWS[] = { { "side", Vector3(0.45, 0.05, 0.0) }, { "front", Vector3(0.0, 0.05, -0.45) }, { "back", Vector3(0.0, 0.05, 0.45) }, { "above", Vector3(0.0, 0.45, -0.2) }, { "tips_low", Vector3(-0.30, -0.10, -0.30) },
	{ "below", Vector3(0.0, -0.45, -0.12) }, { "left", Vector3(-0.45, 0.05, 0.0) }, { "below_back", Vector3(0.25, -0.38, 0.30) }, { "above_back", Vector3(-0.2, 0.38, 0.3) }, { "front_low", Vector3(0.1, -0.22, -0.42) },
	{ "hand_palm", Vector3() }, { "hand_back", Vector3() }, { "hand_front", Vector3() }, { "hand_wrist", Vector3() }, { "hand_thumb", Vector3() }, { "hand_pinky", Vector3() }, { "photo_back", Vector3() }, { "photo_pinky", Vector3() },
	{ "profile_a", Vector3() }, { "profile_b", Vector3() } };
constexpr int VIEW_COUNT = sizeof(VIEWS) / sizeof(VIEWS[0]);

Vector3 rounded(const Vector3 &p_at, double p_step = 0.01) {
	return p_at.snapped(Vector3(p_step, p_step, p_step));
}

String millimetres(const Variant &p_list, const char *p_format = "%.1f") { // of an array of metres: "1.0/2.0/-"
	const Array list = p_list;
	PackedStringArray out;
	for (int64_t i = 0; i < list.size(); i++) {
		out.push_back(Math::is_inf((double)list[i]) ? String("-") : vformat(p_format, (double)list[i] * 1000.0));
	}
	return String("/").join(out);
}

double triangle_distance(const Vector3 &p, const Vector3 &a, const Vector3 &b, const Vector3 &c) {
	Vector3 normal = (b - a).cross(c - a);
	if (normal.length_squared() > 1e-14) {
		normal.normalize();
		const Vector3 q = p - normal * (p - a).dot(normal);
		if ((b - a).cross(q - a).dot(normal) >= 0.0 && (c - b).cross(q - b).dot(normal) >= 0.0 && (a - c).cross(q - c).dot(normal) >= 0.0) {
			return p.distance_to(q);
		}
	}
	Geometry3D *geometry = Geometry3D::get_singleton();
	return MIN(p.distance_to(geometry->get_closest_point_to_segment(p, a, b)), MIN(p.distance_to(geometry->get_closest_point_to_segment(p, b, c)), p.distance_to(geometry->get_closest_point_to_segment(p, c, a))));
}
} // namespace

void HandGrabLab::_ready() {
	shots = lab_flag("--grab-shots");
	checking = lab_flag("--grab-check");
	interactive = !shots && !checking;
	no_grip = lab_flag("--no-grip");
	shot_dir = lab_argument("--shot-dir", "E:/Temp/claude/ikvideo/grab");
	view_scale = lab_argument("--view-scale", "1").to_float();
	const String chosen = lab_argument("--items");
	items = chosen.is_empty() ? items : chosen.split(",");
	show_contacts = lab_env("NOCONTACT").is_empty();
	contact_dots = lab_env("CONTACT_DOTS") == "1";
	show_bones = lab_flag("--bones");
	hide_skin = lab_flag("--hide-skin");
	finger_colors = !lab_flag("--no-finger-colors");
	torso_hidden = !lab_flag("--show-torso");
	if (shots) {
		DirAccess::make_dir_recursive_absolute(shot_dir);
	}
	lab_sun(this, Vector3(-50.0, 35.0, 0.0))->set_shadow(true);
	lab_sky(this, Color(0.5, 0.55, 0.62), Color(0.6, 0.6, 0.62));
	lab_box(this, Vector3(30.0, 0.4, 30.0), Vector3(0.0, -0.2, 0.0));
	player = lab_scene<Player>("res://actors/player/player.tscn");
	player->third_person_start = true;
	add_child(player);
	player->set_global_position(Vector3(0.0, 0.05, 0.0));
	hands = Object::cast_to<PlayerItemHands>(player->item_hands);
	player->skeleton->connect("skeleton_updated", callable_mp(this, &HandGrabLab::on_pose));
	camera = memnew(Camera3D);
	camera->set_fov(30.0);
	add_child(camera);
	camera->make_current();
	if (interactive) {
		build_ui();
	}
	task = play();
}

LabTask HandGrabLab::play() {
	co_await lab_physics_frames(this, 40); // (the hand's IK is made and its skin read meanwhile)
	if (!interactive) {
		co_await show_items();
		co_return;
	}
	if (lab_flag("--auto-demo")) {
		co_await demo();
		co_return;
	}
	co_await lab_physics_frames(this, lab_flag("--slider-test") ? 61 : (lab_flag("--reach-check") || lab_flag("--walk-check") ? 41 : 21));
	const String profile = lab_argument("--fist-profile"), screen = lab_argument("--ui-shot");
	if (lab_flag("--slider-test")) {
		co_await slider_test();
	} else if (lab_flag("--reach-check")) {
		co_await reach_check();
	} else if (lab_flag("--walk-check")) {
		co_await walk_check();
	} else if (lab_flag("--clip-sweep")) {
		co_await clip_sweep();
	} else if (lab_flag("--palm-check")) {
		co_await palm_check();
	} else if (lab_flag("--deform-check")) {
		co_await deform_check();
	} else if (lab_flag("--clip-fingers")) {
		co_await clip_fingers();
	} else if (!profile.is_empty()) {
		co_await fist_profile(profile);
	} else if (!screen.is_empty()) {
		co_await screen_picture(screen);
	}
}

void HandGrabLab::_process(double p_delta) {
	camera->make_current(); // (the player's own third-person camera takes over when it spawns)
	if (interactive) {
		update_ui(p_delta);
	} else {
		show_skin();
	}
}

void HandGrabLab::_physics_process(double) {
	frame++;
	if (hand() == nullptr) {
		if (frame >= 20) {
			hands->_ready_skeleton(); // (the hand IK is made the first time the hands are used)
		}
		return;
	}
	if (hand()->get_hand_mesh_version() != hand_mesh_seen) { // (the modifier rebuilt the hand's meshes with its metacarpals: read them again)
		hand_mesh_seen = hand()->get_hand_mesh_version();
		body_mesh.unref();
		body_copies.clear();
		show_skin();
		if (skin.ready()) {
			read_skin();
		}
	}
	if (frame >= 30 && !skin.ready()) {
		read_skin();
	}
	if (shots) {
		contact_report(); // (the spheres are in the pictures too)
	}
	static const bool log = !lab_env("FPSLOG").is_empty();
	if (log && frame % 120 == 0) {
		const Performance *monitor = Performance::get_singleton();
		UtilityFunctions::print(vformat("FPS %d %.0f process %.1f ms physics %.1f ms hand pass max %.2f ms ", frame, Engine::get_singleton()->get_frames_per_second(), monitor->get_monitor(Performance::TIME_PROCESS) * 1000.0,
										monitor->get_monitor(Performance::TIME_PHYSICS_PROCESS) * 1000.0, hand()->get_pass_us_max() / 1000.0),
				hand()->get_phase_worst());
		hand()->set_pass_us_max(0);
	}
}

void HandGrabLab::read_skin() {
	skin.read(player, body_mesh.is_valid() ? body_mesh : body_node()->get_mesh(), body_node()->get_skin());
}

// --- each item held, seen from every side and measured ---

void HandGrabLab::equip(const String &p_id) {
	const Ref<Item> item = lab_load<Item>(vformat("res://items/%s.tres", p_id));
	const Ref<GripArea> area = item->grip_area;
	const String tilt = lab_env("GRIPTILT"), roll = lab_env("GRIPROLL"), shift = lab_env("GRIPSHIFT"), room = lab_env("PALMROOM");
	if (!tilt.is_empty()) { // (the item's angle across the palm)
		item->grip_tilt_degrees = tilt.to_float();
	}
	if (area.is_valid()) {
		if (!roll.is_empty()) { // (about the way the fingers point: one end of a handle lies higher off the palm)
			area->transform.basis = area->transform.basis * Basis(Vector3(0, 0, 1), Math::deg_to_rad(roll.to_float()));
		}
		if (!shift.is_empty()) { // (the way the fingers point: the handle sits nearer the finger bases or the palm)
			area->transform.origin += area->down() * shift.to_float();
		}
		if (!room.is_empty()) { // (above the palm)
			area->palm_room = room.to_float();
		}
	}
	const PackedFloat64Array moved = lab_argument("--held-shift").split_floats(","); // (in the hand bone's frame)
	if (moved.size() == 3) {
		item->held_position += Vector3(moved[0], moved[1], moved[2]);
	}
	Object::cast_to<Inventory>(player->inventory)->add_item(item, 1);
	hands->set_carried(item);
	player->carry_item(item);
}

// What is set on the hand every frame an item is shown.
void HandGrabLab::tune() {
	PlayerHandHoldIKModifier *ik = hand();
	ik->set_record_bones(true);
	if (checking) {
		ik->set_contact_view_touch(LAB_TOUCH_GAP); // (the per-bone skin report)
	}
	ik->set_use_real_item_shape(!lab_flag("--proxy-shape")); // (else the fingers close on the item's sphere or cylinder stand-in)
	ik->set_only_digit(lab_argument("--digit"));
	const String closure = lab_env("CLOSURE"), scale = lab_env("GRIPSCALE"), fit = lab_env("CLOSEFIT");
	if (!closure.is_empty() && carried() != nullptr) {
		carried()->grip_closure = closure.to_float();
	}
	if (!fit.is_empty()) {
		ik->set_close_amount(fit.to_float());
		ik->set_grip_scale(0.02);
	}
	if (!scale.is_empty()) {
		ik->set_grip_scale(scale.to_float());
	}
	if (no_grip && carried() != nullptr) {
		ik->set_grip_weight(0.0);
		if (carried()->grip_area.is_valid()) {
			carried()->grip_area->fingers_close = false;
		}
	}
}

LabTask HandGrabLab::show_items() {
	PackedStringArray results;
	for (int i = 0; i < items.size(); i++) {
		const String id = items[i];
		if (id != "none") {
			equip(id);
		}
		for (int at = 1; at < SETTLE + VIEW_FRAMES * VIEW_COUNT; at++) {
			tune();
			if (at == SETTLE && carried() != nullptr) {
				if (i == 0 && lab_flag("--skin-radii")) {
					skin.print_radii();
				}
				measure(id);
			}
			if (at >= SETTLE) {
				const View &view = VIEWS[(at - SETTLE) / VIEW_FRAMES];
				look_from(view.name);
				if (shots && (at - SETTLE) % VIEW_FRAMES == 4) {
					UtilityFunctions::print("SHOT_CAMERA ", id, " ", view.name, " ", camera_text());
					co_await picture(vformat("%s/%s_%s.png", shot_dir, id, view.name));
				}
			}
			co_await lab_physics_frame(this);
		}
		hands->set_carried(Variant());
		player->carry_item(Variant());
		co_await lab_physics_frame(this);
	}
	UtilityFunctions::print(vformat("GRAB_CHECK %s | %s", failures.is_empty() ? "PASS" : "FAIL", String("; ").join(failures)));
	get_tree()->quit(failures.is_empty() || !checking ? 0 : 1);
}

LabTask HandGrabLab::picture(String p_path) {
	co_await LabSignal(RenderingServer::get_singleton(), "frame_post_draw");
	lab_picture(this, p_path);
}

// What the cameras look at: the empty hand's knuckles, where the hand holds a long item, the item, or the hand.
Vector3 HandGrabLab::hand_focus() const {
	const Skeleton3D *skeleton = player->skeleton;
	const Transform3D world = skeleton->get_global_transform();
	const PlayerHandHoldIKModifier *ik = hand();
	if (carried() == nullptr && skin.has_pose()) {
		const int knuckle = skin.digit_bone("Middle", 1);
		if (skin.posed(knuckle)) {
			return world.xform(skin.final_pose(knuckle).origin);
		}
	}
	if (ik != nullptr && carried() != nullptr && ik->get__grip_center() != Vector3()) {
		return world.xform(ik->get__grip_center());
	}
	if (held_model() != nullptr) {
		return held_model()->get_global_position();
	}
	if (ik != nullptr && ik->get_debug_wrist().has(StringName("right"))) {
		return lab_side(ik->get_debug_wrist(), "right");
	}
	return world.xform(skeleton->get_bone_global_pose(skeleton->find_bone(player->body->resolve_bone_name("RightHand"))).origin);
}

String HandGrabLab::camera_text() const {
	const Vector3 at = camera->get_global_position(), turn = camera->get_global_rotation_degrees(), from = at - hand_focus();
	return vformat("camera pos (%.2f, %.2f, %.2f)  rot (%.0f, %.0f, %.0f) deg  from the hand (%.2f, %.2f, %.2f) m, distance %.2f", at.x, at.y, at.z, turn.x, turn.y, turn.z, from.x, from.y, from.z, from.length());
}

void HandGrabLab::look_from(const String &p_view) {
	const Vector3 at = hand_focus();
	const double low_carry = carried() != nullptr && carried()->carry_pose != 0 ? 1.7 : 1.0; // (further back: the sleeve and the hip are in the way)
	Vector3 from, up(0, 1, 0);
	for (const View &view : VIEWS) {
		from = p_view == view.name ? view.from * low_carry * view_scale : from;
	}
	const LabHandSkin::Frame frame_now = skin.frame();
	const Vector3 normal = frame_now.normal, fingers = frame_now.fingers;
	const Dictionary palm = hand()->get_debug_palm_world();
	if (p_view.begins_with("profile") && !palm.is_empty()) { // (across the palm: the fingers' arcs round the item seen from the side)
		const Vector3 out = palm["normal"], across = out.cross(palm["fingers"]).normalized();
		from = ((p_view == "profile_a" ? across : -across) * 0.4 + out * 0.05) * view_scale;
	} else if (p_view.begins_with("photo_") && frame_now.known) { // (the two views of a photographed fist: its back with the fingers pointing right, and the little finger's side with them pointing up)
		const Vector3 across = frame_now.across();
		const bool back = p_view == "photo_back";
		from = (back ? -normal : across) * 0.34 * view_scale;
		up = back ? (across.cross(from.normalized()).dot(fingers) > 0.0 ? across : -across) : -fingers;
		camera->look_at_from_position(at + from, at, up);
		return;
	} else if (p_view.begins_with("hand_") && frame_now.known) { // (the six sides of the hand, whatever way the arm points)
		const String side = p_view.trim_prefix("hand_");
		const Vector3 across = frame_now.across();
		const Vector3 way = side == "palm" ? normal : side == "back" ? -normal : side == "front" ? fingers : side == "wrist" ? -fingers : side == "thumb" ? -across : across;
		from = way * 0.32 * view_scale;
		up = side == "palm" || side == "back" ? fingers : normal;
		camera->look_at_from_position(at + from, at, Math::abs(way.dot(up)) < 0.95 ? up : Vector3(0, 1, 0));
		return;
	}
	if (from.length_squared() < 0.0001) {
		from = Vector3(0.4, 0.05, 0.0) * view_scale;
	}
	camera->look_at_from_position(at + from, at, Math::abs(from.normalized().y) < 0.95 ? up : Vector3(0, 0, -1));
}

// --- the grab check ---

void HandGrabLab::measure(const String &p_id) {
	PlayerHandHoldIKModifier *ik = hand();
	String line = vformat("%s:%s", p_id, measure_skin(p_id));
	String worst;
	const double clearance = body_clearance(worst);
	line += vformat(" body_clear=%.1fmm [%s]", clearance * 1000.0, worst);
	if (clearance < BODY_MIN) {
		fail(vformat("%s inside the body by %.1f mm", p_id, -clearance * 1000.0));
	}
	const Vector3 ideal = ik->get_debug_ideal_local();
	const Dictionary bones = ik->get_debug_bones(), palm = ik->get_debug_palm_world();
	line += vformat(" palm=%.1fmm ideal_held=(%.3f, %.3f, %.3f) joints(shoulder %s elbow %s wrist %s target %s)", ik->get_debug_palm_gap() * 1000.0, ideal.x, ideal.y, ideal.z, rounded(lab_side(bones, "RightArm")),
			rounded(lab_side(bones, "RightForeArm")), rounded(lab_side(ik->get_debug_wrist(), "right")), rounded(hands->_carry_point()));
	if (!palm.is_empty()) {
		line += vformat(" dirs(normal %s, fingers %s, forearm %s)", rounded(palm["normal"]), rounded(palm["fingers"]), rounded(palm["forearm"]));
	}
	std::map<String, Array> skin_gaps; // per bone
	const Array nearest = ik->get_debug_contacts().get("nearest", Array());
	for (int64_t i = 0; i < nearest.size(); i++) {
		const Dictionary entry = nearest[i];
		Array &gaps = skin_gaps[entry["finger"]];
		if (gaps.is_empty()) {
			gaps = Array::make(INFINITY, INFINITY, INFINITY);
		}
		gaps[(int)entry["bone"]] = entry["gap"];
	}
	for (const char *digit : LAB_DIGITS) {
		const PackedVector3Array joints = ik->get_debug_hand_joints().get(digit, PackedVector3Array());
		if (lab_is_finger(digit) && joints.size() >= 4) { // (the angle between a finger's successive bones: wrist, knuckle, middle, end, tip)
			PackedStringArray bends;
			for (int k = 0; k < MIN((int)joints.size() - 2, 3); k++) {
				const double angle = Math::rad_to_deg((joints[k + 1] - joints[k]).angle_to(joints[k + 2] - joints[k + 1])), limit = FLEXION_MAX[k] + (k == 0 && String(digit) == "Pinky" ? 5.0 : 0.0);
				bends.push_back(vformat("%.0f", angle));
				if (angle > limit) {
					fail(vformat("%s %s joint %d bends %.0f degrees (a hand's limit %.0f)", p_id, digit, k, angle, limit));
				}
			}
			line += vformat(" flex_%s=%s", digit, String("/").join(bends));
		}
		line += vformat(" | %s touch=%.1f clip=%.1f up=%.0f bones=%s skin=%s mm", digit, (double)ik->get_debug_touch().get(digit, 1.0) * 1000.0, (double)ik->get_debug_clip().get(digit, 0.0) * 1000.0,
				(double)ik->get_debug_tip_up().get(digit, 0.0) * 1000.0, millimetres(ik->get_debug_segments().get(digit, Array()), "%.0f"), millimetres(skin_gaps[digit]));
	}
	UtilityFunctions::print("GRAB_ITEM ", line);
}

// The distance of every vertex of the hand's skin to the item (its real surface when the fingers closed on it, else the stand-in): below 0 it is inside.
String HandGrabLab::measure_skin(const String &p_id) {
	PlayerHandHoldIKModifier *ik = hand();
	const int bone = skin.bone("RightHand");
	if (!skin.posed(bone) || ik->get_grip_radius() <= 0.0) {
		return String();
	}
	const Transform3D pose = skin.final_pose(bone);
	const Vector3 centre = pose.xform(ik->get_grip_local()), half_axis = pose.basis.orthonormalized().xform(ik->get_grip_axis_local()) * ik->get_grip_half_length();
	double low = INFINITY;
	int inside = 0, near = 0;
	std::vector<Vector3> points;
	std::map<String, double> closest;
	std::map<String, std::vector<double>> around; // the skin within 2 cm: how close the typical point is says whether a part lies on the item or hovers over it
	for (const LabHandSkin::Vertex &vertex : skin.vertices) {
		Vector3 at;
		if (!skin.place(vertex, at)) {
			continue;
		}
		points.push_back(at);
		const double gap = ik->_surface(at, centre, half_axis);
		low = MIN(low, gap);
		inside += gap < 0.0 ? 1 : 0;
		near += gap < 0.002 ? 1 : 0;
		const auto found = closest.find(vertex.part);
		closest[vertex.part] = found == closest.end() ? gap : MIN(found->second, gap);
		if (gap < 0.02) {
			around[vertex.part].push_back(gap * 1000.0);
		}
	}
	String line = vformat(" SKIN(min=%.1fmm inside=%d near=%d of %d;", low * 1000.0, inside, near, (int)skin.vertices.size()), hover;
	for (auto &entry : closest) {
		line += vformat(" %s=%.1f", entry.first, entry.second * 1000.0);
		if (!no_grip && lab_is_finger(entry.first) && entry.second > SKIN_TOUCH) {
			fail(vformat("%s %s skin is %.1f mm from the item (not touching)", p_id, entry.first, entry.second * 1000.0));
		}
	}
	for (auto &entry : around) {
		std::vector<double> &gaps = entry.second;
		std::sort(gaps.begin(), gaps.end());
		hover += vformat(" %s:%d/%.1f/%.1f", entry.first, (int)gaps.size(), gaps[gaps.size() / 2], gaps[(size_t)(gaps.size() * 0.9)]);
	}
	line += vformat(") HOVER(within 2 cm: count/median mm/p90 mm;%s)", hover);
	if (!no_grip) {
		if (low < SKIN_MIN) {
			fail(vformat("%s the hand's skin is %.1f mm inside the item", p_id, -low * 1000.0));
		}
		line += grip_area_share(p_id, points);
	}
	return line + vformat(" EXTRA(%s thumb %s) CUP(%s) META(%s)", ik->get__joint_extra(), ik->get__thumb_flex(), ik->get__cup(), ik->get_debug_meta());
}

// How many of the hand's touches (skin points within GRIP_TOUCH of the item's own triangles, not of its physics collider, whose distances outside are short) are in the item's grip area.
String HandGrabLab::grip_area_share(const String &p_id, const std::vector<Vector3> &p_points) {
	const Ref<GripArea> area = carried()->grip_area;
	const Node3D *model = held_model();
	if (area.is_null() || model == nullptr) {
		return String();
	}
	std::vector<Vector3> faces;
	AABB bounds;
	TypedArray<Node> nodes = model->find_children("*", "MeshInstance3D", true, false);
	nodes.push_back(model);
	for (int64_t i = 0; i < nodes.size(); i++) {
		const MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(nodes[i]);
		if (instance == nullptr || instance->get_mesh().is_null()) {
			continue;
		}
		const Transform3D place = instance->get_global_transform();
		for (const Vector3 &vertex : instance->get_mesh()->get_faces()) {
			const Vector3 at = place.xform(vertex);
			if (faces.empty()) {
				bounds = AABB(at, Vector3());
			}
			bounds.expand_to(at);
			faces.push_back(at);
		}
	}
	bounds = bounds.grow(GRIP_TOUCH);
	const Transform3D to_model = model->get_global_transform().affine_inverse(), world = player->skeleton->get_global_transform();
	const double scale = model->get_global_transform().basis.get_scale().x;
	int touches = 0, in_area = 0;
	for (const Vector3 &point : p_points) {
		const Vector3 at = world.xform(point);
		if (!bounds.has_point(at)) {
			continue;
		}
		bool touching = false;
		for (size_t i = 0; i + 2 < faces.size() && !touching; i += 3) {
			touching = triangle_distance(at, faces[i], faces[i + 1], faces[i + 2]) < GRIP_TOUCH;
		}
		touches += touching ? 1 : 0;
		in_area += touching && area->distance(to_model.xform(at)) * scale < MAX(GRIP_AREA_MARGIN, area->touch_reach) ? 1 : 0;
	}
	if (touches > 0 && (double)in_area / touches < GRIP_AREA_SHARE) {
		fail(vformat("%s only %d of the hand's %d touches are in its grip area", p_id, in_area, touches));
	}
	return vformat(" grip_area=%d/%d touches", in_area, touches);
}

// The carried item against the legs and the torso: points on the lines between the corners of its meshes' boxes against capsules along the bones (below 0: inside).
double HandGrabLab::body_clearance(String &r_worst) const {
	const Node3D *model = held_model();
	if (model == nullptr) {
		return INFINITY;
	}
	const Dictionary bones = hand()->get_debug_bones();
	const struct {
		const char *from, *to;
		double radius;
	} capsules[] = { { "LeftUpLeg", "LeftLeg", 0.085 }, { "LeftLeg", "LeftFoot", 0.055 }, { "RightUpLeg", "RightLeg", 0.085 }, { "RightLeg", "RightFoot", 0.055 }, { "Hips", "Spine2", 0.12 }, { "Spine2", "Head", 0.09 } };
	double clearance = INFINITY;
	const TypedArray<Node> meshes = model->find_children("*", "MeshInstance3D", true, false);
	for (int64_t m = 0; m < meshes.size(); m++) {
		const MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(meshes[m]);
		const AABB box = instance->get_aabb();
		for (int a = 0; a < 8; a++) {
			for (int b = a + 1; b < 8; b++) {
				for (const double t : { 0.0, 0.33, 0.67, 1.0 }) {
					const Vector3 at = instance->get_global_transform().xform(box.get_endpoint(a).lerp(box.get_endpoint(b), t));
					for (const auto &capsule : capsules) {
						if (!bones.has(StringName(capsule.from)) || !bones.has(StringName(capsule.to))) {
							continue;
						}
						const double gap = at.distance_to(Geometry3D::get_singleton()->get_closest_point_to_segment(at, lab_side(bones, capsule.from), lab_side(bones, capsule.to))) - capsule.radius;
						if (gap < clearance) {
							clearance = gap;
							r_worst = vformat("point %s, %s to %s", rounded(at), capsule.from, capsule.to);
						}
					}
				}
			}
		}
	}
	return clearance;
}

// --- the demo: each item in turn, without the keyboard (spawn, G, hold, report); the camera follows and turns slowly ---

LabTask HandGrabLab::demo() {
	constexpr int ORBIT_START = 190; // the frame the full turn starts at: the reach and the grab are over
	const int phase = lab_argument("--demo-phase", "260").to_int(); // 30 frames idle, then G
	const String chosen = lab_argument("--demo-items");
	const bool clips = lab_flag("--clips"), orbit = lab_flag("--orbit-360"), spikes = lab_flag("--spike-debug"), slow_clips = !lab_argument("--clip-speed").is_empty();
	PackedStringArray reports;
	for (const String &id : chosen.is_empty() ? items : chosen.split(",")) {
		reset_item(id);
		const bool low_carry = lab_load<Item>(vformat("res://items/%s.tres", id))->carry_pose != 0;
		distance = (low_carry ? 1.0 : 0.55) * view_scale;
		pitch = 0.2;
		yaw = low_carry ? 1.7 : 2.7; // (a low carry is seen from the side: the pedestal is in the way from the front)
		double start_yaw = 0.0, arm_step = 0.0, curl_step = 0.0, curl_jerk = 0.0;
		int arm_step_at = 0;
		bool had_arm = false, had_clip_hand = false;
		Vector3 last_wrist, last_elbow, last_clip_hand;
		std::map<String, double> last_curl, last_delta;
		for (int t = 0; t < phase; t++) {
			PlayerHandHoldIKModifier *ik = hand();
			const double clock = hands->get_t();
			if (t == 30) {
				hands->pick_up(pickup);
			} else if (t == 100 && clips && id == "stone") { // (the authored clips alone: the stone is swung, the apple is thrown)
				hands->swing_carried();
			} else if (t == 100 && clips && id == "apple" && !slow_clips) { // (a slow throw would still be playing when the next item starts)
				player->_look_pitch = 0.0;
				hands->throw_carried();
			} else if (t == 120 && lab_flag("--eat") && (id == "apple" || id == "medikit")) {
				hands->use_carried();
			}
			if (orbit && t >= ORBIT_START) { // one full turn round the held item, rising above it and sinking below it once
				start_yaw = t == ORBIT_START ? yaw : start_yaw;
				const double share = MIN((double)(t - ORBIT_START) / MAX(phase - ORBIT_START - 10, 1), 1.0);
				yaw = start_yaw + share * Math_TAU;
				pitch = 0.15 + 0.65 * Math::sin(share * Math_TAU);
			} else if (t > 30) {
				yaw += 0.003;
			}
			const int mode = hands->get_mode();
			if (clips && skin.has_pose() && (mode == PlayerItemHands::CLIP_SWING || mode == PlayerItemHands::CLIP_THROW || mode == PlayerItemHands::RETURN)) {
				const Skeleton3D *skeleton = player->skeleton;
				const Transform3D to_player = player->get_global_transform().affine_inverse() * skeleton->get_global_transform();
				const auto at = [&](const char *p_role) { return to_player.xform(skeleton->get_bone_global_pose(skin.bone(p_role)).origin); };
				const Vector3 here = at("RightHand");
				if (had_clip_hand) {
					UtilityFunctions::print("CLIP_STEP item=", id, " t=", t, " mode=", PlayerItemHands::mode_name(mode), " step_mm=", Math::round(here.distance_to(last_clip_hand) * 1000.0), " hand=", rounded(here), " hips=", rounded(at("Hips")),
							" body_pos=", rounded(player->body->get_position()), " body_yaw=", Math::snapped((double)player->body->get_rotation().y, 0.01));
				}
				had_clip_hand = true;
				last_clip_hand = here;
			}
			if (t > 25) { // the arm's largest move in one frame (as the IK placed it)
				ik->set_record_bones(true);
				if (ik->get_debug_wrist().has(StringName("right")) && ik->get_debug_bones().has(StringName("RightForeArm"))) {
					const Vector3 wrist = lab_side(ik->get_debug_wrist(), "right"), elbow = lab_side(ik->get_debug_bones(), "RightForeArm");
					const double jump = had_arm ? MAX(wrist.distance_to(last_wrist), elbow.distance_to(last_elbow)) : 0.0;
					if (jump > arm_step) {
						arm_step = jump;
						arm_step_at = t;
					}
					if (jump > 0.04 && spikes) {
						UtilityFunctions::print(vformat("ARM_JUMP item=%s t=%d jump_mm=%.0f mode=%s clock=%.2f", id, t, jump * 1000.0, PlayerItemHands::mode_name(mode), clock));
					}
					had_arm = true;
					last_wrist = wrist;
					last_elbow = elbow;
				}
			}
			if (t > 30) { // how much each finger's curl changes in a frame, and how much that change changes: a jerk shows as a spike
				const Dictionary curls = ik->get__finger_curl();
				const Array digits = curls.keys();
				for (int64_t i = 0; i < digits.size(); i++) {
					const String digit = digits[i];
					const double curl = (double)curls[digits[i]] * ik->get__grip_amount();
					if (last_curl.count(digit)) {
						const double delta = Math::abs(curl - last_curl[digit]);
						if (delta > 0.05 && spikes) {
							UtilityFunctions::print(vformat("CURL_SPIKE item=%s t=%d finger=%s step=%.3f curl=%.3f amount=%.3f mode=%s clock=%.2f", id, t, digit, delta, curl, ik->get__grip_amount(), PlayerItemHands::mode_name(mode), clock));
						}
						curl_step = MAX(curl_step, delta);
						curl_jerk = last_delta.count(digit) ? MAX(curl_jerk, Math::abs(delta - last_delta[digit])) : curl_jerk;
						last_delta[digit] = delta;
					}
					last_curl[digit] = curl;
				}
			}
			if (t == phase - 1) {
				String gaps;
				const Dictionary tips = ik->get_debug_grip();
				const Array digits = tips.keys();
				for (int64_t i = 0; i < digits.size(); i++) {
					gaps += vformat(" %s=%.1f", digits[i], (double)tips[digits[i]] * 1000.0);
				}
				reports.push_back(vformat("%s: carried=%s palm=%.1fmm gaps(mm)%s max_curl_step=%.4f max_curl_jerk=%.4f max_arm_step=%.0fmm@t%d", id, carried() != nullptr ? String(carried()->id) : String("nothing"), ik->get_debug_palm_gap() * 1000.0,
						gaps, curl_step, curl_jerk, arm_step * 1000.0, arm_step_at));
			}
			co_await lab_physics_frame(this);
		}
	}
	UtilityFunctions::print("GRAB_DEMO ", String(" | ").join(reports));
	get_tree()->quit();
}
