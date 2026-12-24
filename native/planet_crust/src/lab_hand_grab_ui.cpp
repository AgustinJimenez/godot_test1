// The interactive half of the hand grab lab: the pedestal, the keys and the mouse, the grip and pickup sliders, the small views, what is drawn of the body, the contact spheres and the text.
#include "lab_hand_grab_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
constexpr double PEDESTAL_TOP = 1.05;
const Vector3 PEDESTAL_AT(0.1, 0.0, -0.36);
const Vector2 SMALL_VIEW(360.0, 260.0);
constexpr double SMALL_GAP = 0.004; // m: a gap up to this is yellow in the contact view, more is red

Color digit_paint(const String &p_part) { // the fingers painted on the real skin
	const Color colors[] = { Color(1.0, 0.1, 0.1), Color(1.0, 0.9, 0.0), Color(0.1, 0.9, 0.2), Color(0.1, 0.8, 1.0), Color(0.9, 0.2, 1.0) };
	for (int i = 0; i < 5; i++) {
		if (p_part == LAB_DIGITS[i]) {
			return colors[i];
		}
	}
	return Color(0.95, 0.95, 0.95);
}

Ref<StandardMaterial3D> overlay(int p_priority) { // unlit, coloured by the vertices, drawn over everything
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	material->set_render_priority(p_priority);
	return material;
}

Label *outlined(CanvasLayer *p_layer) {
	Label *label = memnew(Label);
	label->add_theme_color_override("font_outline_color", Color(0, 0, 0));
	label->add_theme_constant_override("outline_size", 6);
	p_layer->add_child(label);
	return label;
}

void anchor(Control *p_control, double p_x, double p_y, const Rect2 &p_rect) { // one anchor point, the rectangle in pixels from it
	p_control->set_anchor(SIDE_LEFT, p_x);
	p_control->set_anchor(SIDE_RIGHT, p_x);
	p_control->set_anchor(SIDE_TOP, p_y);
	p_control->set_anchor(SIDE_BOTTOM, p_y);
	p_control->set_offset(SIDE_LEFT, p_rect.position.x);
	p_control->set_offset(SIDE_RIGHT, p_rect.get_end().x);
	p_control->set_offset(SIDE_TOP, p_rect.position.y);
	p_control->set_offset(SIDE_BOTTOM, p_rect.get_end().y);
}
} // namespace

void HandGrabLab::build_ui() {
	player->set_process_unhandled_input(false); // (the player's own mouse look and keys: the camera here is the lab's)
	player->movement_input_override = Vector2();
	const Vector3 size(0.22, PEDESTAL_TOP, 0.22);
	lab_box_mesh(lab_box(this, size, PEDESTAL_AT + Vector3(0.0, PEDESTAL_TOP * 0.5, 0.0)), size, Vector3(), lab_paint(Color(0.5, 0.36, 0.22)));
	spawn_pickup(selected);
	Ref<ImmediateMesh> lines;
	lines.instantiate();
	bone_lines = lab_mesh(this, lines, Vector3(), overlay(100));
	bone_lines->set_as_top_level(true);
	CanvasLayer *layer = memnew(CanvasLayer);
	text = outlined(layer);
	text->set_position(Vector2(12.0, 10.0));
	grip_slider = add_slider(layer, 260.0, -90.0, 1.0, 0.01, grip_label);
	grip_slider->connect("drag_started", callable_mp(this, &HandGrabLab::on_grip_drag).bind(true));
	grip_slider->connect("drag_ended", callable_mp(this, &HandGrabLab::on_grip_drag).unbind(1).bind(false));
	grip_slider->connect("value_changed", callable_mp(this, &HandGrabLab::on_grip_slider));
	pick_slider = add_slider(layer, 300.0, -170.0, 100.0, 1.0, pick_label);
	pick_slider->connect("drag_started", callable_mp(this, &HandGrabLab::on_pick_drag).bind(true));
	pick_slider->connect("drag_ended", callable_mp(this, &HandGrabLab::on_pick_drag).unbind(1).bind(false));
	pick_slider->connect("value_changed", callable_mp(this, &HandGrabLab::on_pick_slider));
	build_small_views(layer);
	add_child(layer);
	const String grip = lab_argument("--grip");
	if (!grip.is_empty()) {
		grip_slider->set_value_no_signal(grip.to_float());
		grip_manual = true;
	}
	selected = lab_argument("--select", selected);
	if (lab_flag("--no-hud")) { // (for a video)
		show_text = false;
		small_views_on = false;
		show_contacts = lab_env("CONTACTS") == "1";
		for (Control *control : { (Control *)pick_slider, (Control *)pick_label, (Control *)grip_slider, (Control *)grip_label }) {
			control->hide();
		}
	}
}

HSlider *HandGrabLab::add_slider(CanvasLayer *p_layer, double p_half_width, double p_top, double p_max, double p_step, Label *&r_label) {
	r_label = outlined(p_layer);
	anchor(r_label, 0.5, 1.0, Rect2(-p_half_width, p_top, p_half_width * 2.0, 28.0));
	r_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	HSlider *slider = memnew(HSlider);
	slider->set_max(p_max);
	slider->set_step(p_step);
	slider->set_focus_mode(Control::FOCUS_NONE);
	anchor(slider, 0.5, 1.0, Rect2(-p_half_width, p_top + 34.0, p_half_width * 2.0, 26.0));
	p_layer->add_child(slider);
	return slider;
}

// Always on at the right of the screen, each looking at the hand.
void HandGrabLab::build_small_views(CanvasLayer *p_layer) {
	const char *names[] = { "above (fingers up the screen)", "side A", "side B" };
	for (int i = 0; i < 3; i++) {
		SmallView view;
		const double top = 12.0 + i * (SMALL_VIEW.y + 30.0), left = -SMALL_VIEW.x - 12.0;
		view.frame = memnew(SubViewportContainer);
		view.frame->set_stretch(true);
		view.frame->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		anchor(view.frame, 1.0, 0.0, Rect2(left, top, SMALL_VIEW.x, SMALL_VIEW.y));
		SubViewport *viewport = memnew(SubViewport);
		viewport->set_size(SMALL_VIEW);
		viewport->set_update_mode(SubViewport::UPDATE_ALWAYS);
		view.camera = memnew(Camera3D);
		view.camera->set_fov(32.0);
		viewport->add_child(view.camera);
		view.frame->add_child(viewport);
		p_layer->add_child(view.frame);
		view.caption = outlined(p_layer);
		view.caption->set_text(names[i]);
		anchor(view.caption, 1.0, 0.0, Rect2(left, top + SMALL_VIEW.y, SMALL_VIEW.x, 26.0));
		small_views.push_back(view);
	}
}

// --- the item and the pickup ---

void HandGrabLab::spawn_pickup(String p_id) {
	if (UtilityFunctions::is_instance_id_valid(pickup_id)) {
		pickup->queue_free();
	}
	selected = p_id;
	pickup = lab_scene<ItemPickup>("res://levels/props/item_pickup.tscn");
	pickup_id = pickup->get_instance_id();
	pickup->item = lab_load<Item>(vformat("res://items/%s.tres", p_id));
	add_child(pickup);
	pickup->set_global_position(PEDESTAL_AT + Vector3(0.0, PEDESTAL_TOP, 0.0));
}

void HandGrabLab::reset_item(String p_id) {
	const Ref<Item> held(carried());
	if (held.is_valid()) {
		Inventory *inventory = Object::cast_to<Inventory>(player->inventory);
		inventory->remove_item(held, inventory->count_of(held));
	}
	hands->set_carried(Variant());
	player->carry_item(Variant());
	spawn_pickup(p_id);
}

void HandGrabLab::start_pickup() {
	reset_item(selected);
	hands->_end(); // (the hands accept a new pickup only when they are not busy)
	hands->pick_up(pickup);
}

// The pickup by hand, at this frame: it starts one if none runs, and starts again when it is moved back from before the grab.
void HandGrabLab::scrub_to(double p_frame) {
	if (hand() == nullptr) {
		return;
	}
	const double wanted = p_frame / LAB_PICK_FPS;
	if (!hands->get_scrub_active() || hands->get_mode() == PlayerItemHands::IDLE || (carried() != nullptr && wanted < hands->pick_reach_duration())) {
		start_pickup();
	}
	hands->set_scrub_active(true);
	hands->set_scrub_time(wanted);
}

void HandGrabLab::on_grip_drag(bool p_on) {
	grip_drag = p_on;
	grip_manual = grip_manual || p_on;
}

void HandGrabLab::on_pick_drag(bool p_on) {
	pick_drag = p_on;
	if (p_on) {
		scrub_to(pick_slider->get_value()); // (pressing the slider takes the pickup even when it stays at the same frame)
	}
}

void HandGrabLab::on_pick_slider(double p_value) {
	if (pick_drag) { // (the slider following the clock does not take it)
		scrub_to(p_value);
	}
}

void HandGrabLab::_input(const Ref<InputEvent> &p_event) {
	if (!interactive || hands == nullptr) {
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventKey> key = p_event;
	if (motion.is_valid() || button.is_valid()) {
		const Vector2 mouse = get_viewport()->get_mouse_position();
		if (grip_drag || pick_drag || grip_slider->get_global_rect().has_point(mouse) || pick_slider->get_global_rect().has_point(mouse)) {
			return; // (the slider has the mouse)
		}
	}
	if (motion.is_valid()) {
		if (motion->get_button_mask().has_flag(MOUSE_BUTTON_MASK_LEFT) || motion->get_button_mask().has_flag(MOUSE_BUTTON_MASK_RIGHT)) {
			yaw -= motion->get_relative().x * 0.006;
			pitch = CLAMP(pitch + motion->get_relative().y * 0.006, -1.4, 1.4);
		}
	} else if (button.is_valid() && button->is_pressed()) {
		const double zoom = button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? 0.9 : button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN ? 1.1 : 1.0;
		distance = CLAMP(distance * zoom, 0.1, 3.0);
	} else if (key.is_valid() && key->is_pressed() && !key->is_echo()) {
		PlayerHandHoldIKModifier *ik = hand();
		const double usual = PlayerHandHoldIKModifier::relax_scale_default();
		switch (key->get_keycode()) {
			case KEY_G: // (whatever the sliders or an earlier pickup left)
				hands->set_scrub_active(false);
				start_pickup();
				break;
			case KEY_E:
				hands->use_carried();
				break;
			case KEY_R:
				reset_item(selected);
				break;
			case KEY_1:
				reset_item("apple");
				break;
			case KEY_2:
				reset_item("stone");
				break;
			case KEY_3:
				reset_item("metal_bar");
				break;
			case KEY_4:
				reset_item("medikit");
				break;
			case KEY_F:
				if (ik != nullptr) {
					ik->set_grip_enabled(!ik->get_grip_enabled());
				}
				break;
			case KEY_X: // the relaxed pose of the empty hand: the usual, none of it (every finger straight), all of it
				if (ik != nullptr) {
					const double scale = ik->get_relax_scale();
					ik->set_relax_scale(Math::abs(scale - usual) < 0.05 ? 0.0 : (scale < 0.05 ? 1.0 : usual));
				}
				break;
			case KEY_Z:
				grip_manual = false;
				hands->set_scrub_active(false);
				break;
			case KEY_H:
				show_text = !show_text;
				break;
			case KEY_B:
				show_bones = !show_bones;
				break;
			case KEY_C:
				show_contacts = !show_contacts;
				break;
			case KEY_V:
				contact_dots = !contact_dots;
				break;
			case KEY_M:
				hide_skin = !hide_skin;
				break;
			case KEY_K:
				finger_colors = !finger_colors;
				break;
			case KEY_P:
				small_views_on = !small_views_on;
				break;
			case KEY_T:
				torso_hidden = !torso_hidden;
				break;
			default:
				break;
		}
	}
}

// --- every frame ---

void HandGrabLab::update_ui(double p_delta) {
	PlayerHandHoldIKModifier *ik = hand();
	static const bool fist_demo = lab_flag("--fist-demo");
	static const String digit = lab_argument("--digit");
	if (fist_demo) { // (for a video with --write-movie --no-hud: open at the start, a fist at 7 s, then held; the camera turns once round it, rising and sinking once)
		const double t = frame - 60;
		grip_manual = true;
		grip_slider->set_value(CLAMP(t / 420.0, 0.0, 1.0));
		distance = 0.4 * view_scale;
		const double turn = CLAMP((t - 30.0) / 900.0, 0.0, 1.0) * Math_TAU;
		yaw = 2.7 + turn;
		pitch = 0.2 + 0.6 * Math::sin(turn);
		if (t > 960.0) {
			get_tree()->quit();
		}
	}
	if (ik != nullptr && !digit.is_empty()) {
		ik->set_only_digit(digit);
	}
	if (ik != nullptr && no_grip) {
		ik->set_grip_enabled(false); // (the fingers as the animation has them)
	}
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE); // (the player captures the mouse when it spawns)
	focus = focus.lerp(hand_focus(), 1.0 - Math::exp(-8.0 * p_delta));
	camera->look_at_from_position(focus + Vector3(Math::sin(yaw) * Math::cos(pitch), Math::sin(pitch), Math::cos(yaw) * Math::cos(pitch)) * distance, focus);
	draw_bones();
	show_skin();
	update_sliders();
	update_small_views();
	text->set_visible(show_text);
	String line = vformat("G grab    R reset    1 apple  2 stone  3 bar  4 medikit    F grip %s    H hide    K finger colours %s    T torso %s    P small views    Z automatic grip and pickup    X relaxed pose %s (default %.1f, 0 = straight, 1 = full)\n",
						  ik == nullptr || ik->get_grip_enabled() ? "ON" : "OFF", finger_colors ? "ON" : "off", torso_hidden ? "HIDDEN" : "shown", ik != nullptr ? String::num(ik->get_relax_scale(), 1) : String("-"),
						  PlayerHandHoldIKModifier::relax_scale_default()) +
			vformat("mouse: drag = orbit, wheel = zoom\nitem: %s    hands: %s", selected, hands->is_busy() ? "busy" : (carried() != nullptr ? "carrying" : "free"));
	if (ik != nullptr && carried() != nullptr && !ik->get_debug_grip().is_empty()) {
		line += vformat("\npalm %.1f mm", ik->get_debug_palm_gap() * 1000.0);
		const Dictionary gaps = ik->get_debug_grip();
		const Array digits = gaps.keys();
		for (int64_t i = 0; i < digits.size(); i++) {
			line += vformat("   %s %.1f", digits[i], (double)gaps[digits[i]] * 1000.0);
		}
	}
	line += contact_report() + deformation_report();
	text->set_text(line + "\n" + camera_text());
}

void HandGrabLab::update_sliders() {
	const double total = hands->pick_total_duration() * LAB_PICK_FPS, clock = hands->pick_time();
	pick_slider->set_max(Math::round(total));
	if (!pick_drag && clock >= 0.0 && !hands->get_scrub_active()) {
		pick_slider->set_value_no_signal(Math::round(clock * LAB_PICK_FPS)); // (it follows the pickup that runs by itself)
	}
	const char *phase = clock < 0.0 ? (carried() != nullptr ? "held" : "idle") : (clock < hands->pick_reach_duration() ? "reach" : "return");
	pick_label->set_text(vformat("pickup frame %d / %d  (%s, %s)    G starts one, drag to scrub, Z = automatic", (int)pick_slider->get_value(), (int)pick_slider->get_max(), phase, hands->get_scrub_active() ? "by hand" : "automatic"));
	PlayerHandHoldIKModifier *ik = hand();
	static const bool deforming = lab_flag("--deform-check");
	if (ik == nullptr) {
		return;
	}
	ik->set_close_amount(-1.0);
	ik->set_grip_scale(1.0);
	if (!skin.has_extended() && !deforming) {
		return; // (the first two seconds the hand is held extended and measured: the slider waits)
	}
	const bool holding = carried() != nullptr;
	if (!grip_manual) {
		grip_slider->set_value_no_signal(holding ? ik->get__grip_amount() : 0.0);
	} else if (holding) {
		ik->set_grip_scale(grip_slider->get_value());
	} else {
		ik->set_close_amount(grip_slider->get_value() * PlayerHandHoldIKModifier::close_limit()); // (at 1 the most closed hand whose skin stays in range)
	}
	grip_label->set_text(vformat("grip: extended  <  %.2f  >  closed    (%s%s)", grip_slider->get_value(), grip_manual ? "by hand, Z = automatic" : "automatic: drag the slider to take it", holding ? ", on the item" : ", empty hand"));
}

void HandGrabLab::update_small_views() {
	for (const SmallView &view : small_views) {
		view.frame->set_visible(small_views_on);
		view.caption->set_visible(small_views_on);
	}
	const Skeleton3D *skeleton = player->skeleton;
	const int bone = skeleton->find_bone(player->body->resolve_bone_name("RightHand"));
	if (!small_views_on || bone < 0) {
		return;
	}
	const Basis turn = skeleton->get_global_transform().basis * (skin.posed(bone) ? skin.final_pose(bone) : skeleton->get_bone_global_pose(bone)).basis;
	const Vector3 fingers = turn.get_column(1).normalized(), away = player->get_global_position();
	const Vector3 centre = focus + (held_model() == nullptr ? fingers * 0.07 : Vector3()); // (an empty hand: its middle, not the wrist)
	const Vector3 ways[] = { Vector3(0, 1, 0), turn.get_column(0).normalized(), turn.get_column(2).normalized() }; // above, across the palm, through it
	for (size_t i = 0; i < small_views.size(); i++) {
		Vector3 way = ways[i] * 0.32;
		if (i > 0 && (centre + way).distance_to(away) < (centre - way).distance_to(away)) {
			way = -way; // (the side away from the body)
		}
		const Vector3 up = i == 0 ? fingers : Vector3(0, 1, 0);
		small_views[i].camera->look_at_from_position(centre + way, centre, Math::abs(way.normalized().dot(up)) > 0.95 ? Vector3(0, 0, -1) : up);
	}
}

// The hand's bones as the IK left them: a line through the wrist and each digit's joints, a small cross at every joint.
void HandGrabLab::draw_bones() {
	ImmediateMesh *mesh = Object::cast_to<ImmediateMesh>(bone_lines->get_mesh().ptr());
	mesh->clear_surfaces();
	if (!show_bones || hand() == nullptr || hand()->get_debug_hand_joints().is_empty()) {
		return;
	}
	mesh->surface_begin(Mesh::PRIMITIVE_LINES);
	const Dictionary chains = hand()->get_debug_hand_joints();
	const Array names = chains.keys();
	for (int64_t i = 0; i < names.size(); i++) {
		const PackedVector3Array joints = chains[names[i]];
		const auto line = [&](const Vector3 &p_from, const Vector3 &p_to) {
			for (const Vector3 &at : { p_from, p_to }) {
				mesh->surface_set_color(digit_paint(names[i]).lerp(Color(1, 1, 1), 0.3));
				mesh->surface_add_vertex(at);
			}
		};
		for (int64_t k = 0; k < joints.size(); k++) {
			if (k > 0) {
				line(joints[k - 1], joints[k]);
			}
			for (const Vector3 &axis : { Vector3(0.004, 0, 0), Vector3(0, 0.004, 0), Vector3(0, 0, 0.004) }) {
				line(joints[k] - axis, joints[k] + axis);
			}
		}
	}
	mesh->surface_end();
}

// What is drawn of the body: M hides all of it, T leaves only the right forearm and hand, K paints each digit its own colour (so that fingers that look merged can be told apart).
void HandGrabLab::show_skin() {
	const Node3D *model = held_model();
	const TypedArray<Node> parts = player->skeleton->get_children();
	for (int64_t i = 0; i < parts.size(); i++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>(parts[i]);
		if (part != nullptr) {
			const bool held = model != nullptr && (part == model || model->is_ancestor_of(part));
			part->set_visible(held || (!hide_skin && (!torso_hidden || part->get_name() == StringName("male_body"))));
		}
	}
	MeshInstance3D *body = body_node();
	if (body == nullptr || body->get_skin().is_null()) {
		return;
	}
	if (body_mesh.is_null()) {
		body_mesh = body->get_mesh();
	}
	if (!finger_colors && !torso_hidden) {
		body->set_mesh(body_mesh);
		body->set_material_override(Ref<Material>());
		return;
	}
	Ref<ArrayMesh> &copy = body_copies[(finger_colors ? 1 : 0) + (torso_hidden ? 2 : 0)];
	if (copy.is_null()) {
		copy = body_copy(finger_colors, torso_hidden);
	}
	if (paint.is_null()) {
		paint.instantiate();
		paint->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
		paint->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	}
	body->set_mesh(copy);
	body->set_material_override(finger_colors ? paint : Ref<StandardMaterial3D>());
}

// The body with every vertex coloured by the digit that moves it most, and (arm only) just the triangles of the right forearm and hand.
Ref<ArrayMesh> HandGrabLab::body_copy(bool p_paint, bool p_arm_only) const {
	const Skeleton3D *skeleton = player->skeleton;
	const Ref<Skin> binds = body_node()->get_skin();
	const Ref<ArrayMesh> source = body_mesh;
	std::vector<String> parts; // per bind: a part of the hand, "arm" for the forearm, or nothing
	for (int i = 0; i < binds->get_bind_count(); i++) {
		const int bone = binds->get_bind_bone(i);
		const String name = bone >= 0 ? String(skeleton->get_bone_name(bone)) : String(binds->get_bind_name(i));
		parts.push_back(name.contains("RightHand") ? lab_hand_part(name) : name.contains("RightForeArm") ? String("arm") : String());
	}
	Ref<ArrayMesh> copy;
	copy.instantiate();
	copy->set_blend_shape_mode(source->get_blend_shape_mode());
	for (int i = 0; i < source->get_blend_shape_count(); i++) {
		copy->add_blend_shape(source->get_blend_shape_name(i));
	}
	for (int surface = 0; surface < source->get_surface_count(); surface++) {
		Array arrays = source->surface_get_arrays(surface);
		const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
		const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
		const int64_t count = PackedVector3Array(arrays[Mesh::ARRAY_VERTEX]).size(), each = bones.size() / MAX(count, (int64_t)1);
		PackedColorArray colors;
		colors.resize(count);
		std::vector<bool> in_arm(count);
		for (int64_t v = 0; v < count; v++) {
			std::map<String, double> totals;
			for (int64_t k = v * each; k < (v + 1) * each; k++) {
				if (weights[k] > 0.0) {
					totals[parts[bones[k]]] += weights[k];
				}
			}
			String best;
			double most = 0.0;
			for (const auto &entry : totals) {
				if (entry.second > most) {
					most = entry.second;
					best = entry.first;
				}
			}
			in_arm[v] = 1.0 - totals[String()] >= 0.5;
			colors[v] = best.is_empty() || best == "arm" ? Color(0.25, 0.2, 0.18) : digit_paint(best);
		}
		if (p_paint) {
			arrays[Mesh::ARRAY_COLOR] = colors;
		}
		if (p_arm_only) {
			const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
			PackedInt32Array kept;
			for (int64_t t = 0; t + 2 < indices.size(); t += 3) {
				if (in_arm[indices[t]] && in_arm[indices[t + 1]] && in_arm[indices[t + 2]]) {
					kept.push_back(indices[t]);
					kept.push_back(indices[t + 1]);
					kept.push_back(indices[t + 2]);
				}
			}
			arrays[Mesh::ARRAY_INDEX] = kept;
		}
		copy->add_surface_from_arrays(source->surface_get_primitive_type(surface), arrays, source->surface_get_blend_shape_arrays(surface));
		copy->surface_set_material(surface, source->surface_get_material(surface));
	}
	return copy;
}

// A sphere at the nearest skin point of each finger bone: green when it touches the item, yellow for a gap up to 4 mm, red for more (V: also a dot on every skin point that touches). Returns the lines
// for the text: per digit, the gap of its three bones and how many skin points touch.
String HandGrabLab::contact_report() {
	if (contact_view == nullptr) {
		Ref<SphereMesh> sphere;
		sphere.instantiate();
		sphere->set_radius(0.5);
		sphere->set_height(1.0);
		sphere->set_radial_segments(8);
		sphere->set_rings(4);
		Ref<MultiMesh> many;
		many.instantiate();
		many->set_transform_format(MultiMesh::TRANSFORM_3D);
		many->set_use_colors(true);
		many->set_mesh(sphere);
		contact_view = memnew(MultiMeshInstance3D);
		contact_view->set_multimesh(many);
		contact_view->set_material_override(overlay(101));
		contact_view->set_as_top_level(true);
		add_child(contact_view);
	}
	PlayerHandHoldIKModifier *ik = hand();
	const Ref<MultiMesh> many = contact_view->get_multimesh();
	if (!show_contacts || ik == nullptr) {
		if (ik != nullptr) {
			ik->set_contact_view_touch(0.0);
		}
		many->set_instance_count(0);
		return String();
	}
	ik->set_contact_view_touch(LAB_TOUCH_GAP);
	if (Engine::get_singleton()->get_physics_frames() % 6 != 0) {
		return contact_text;
	}
	const Dictionary report = ik->get_debug_contacts();
	contact_text = String();
	if (report.is_empty()) {
		many->set_instance_count(0);
		return contact_text;
	}
	const Color green(0.1, 1.0, 0.2);
	const Transform3D world = player->skeleton->get_global_transform();
	const Array touching = contact_dots ? Array(report["touching"]) : Array(), nearest = report["nearest"];
	many->set_instance_count(touching.size() + nearest.size());
	int index = 0;
	const auto sphere = [&](const Vector3 &p_at, double p_size, const Color &p_color) {
		many->set_instance_transform(index, Transform3D(Basis().scaled(Vector3(p_size, p_size, p_size)), world.xform(p_at)));
		many->set_instance_color(index++, p_color);
	};
	for (int64_t i = 0; i < touching.size(); i++) {
		sphere(touching[i], 0.0022, green);
	}
	std::map<String, PackedStringArray> lines;
	for (int64_t i = 0; i < nearest.size(); i++) {
		const Dictionary entry = nearest[i];
		const double gap = entry["gap"];
		sphere(entry["at"], 0.009, gap <= LAB_TOUCH_GAP ? green : (gap <= SMALL_GAP ? Color(1.0, 0.9, 0.1) : Color(1.0, 0.1, 0.1)));
		PackedStringArray &line = lines[entry["finger"]];
		if (line.is_empty()) {
			line = PackedStringArray({ "-", "-", "-" });
		}
		line[(int)entry["bone"]] = vformat("%.1f(%d)", gap * 1000.0, entry["contacts"]);
	}
	contact_text = "\ncontact view (C): green = touching, yellow = gap up to 4 mm, red = more.  Gap in mm per bone (skin points touching):";
	for (const char *digit : { "Index", "Middle", "Ring", "Pinky", "Thumb" }) {
		if (lines.count(digit)) {
			contact_text += vformat("\n  %s  %s", digit, String("   ").join(lines[digit]));
		}
	}
	return contact_text;
}

// The first two seconds the hand is held fully extended and measured: the 1.0 the rest is compared with.
String HandGrabLab::deformation_report() {
	static const bool deforming = lab_flag("--deform-check") || lab_flag("--clip-fingers");
	PlayerHandHoldIKModifier *ik = hand();
	if (ik != nullptr && !skin.has_extended() && skin.ready() && !deforming) {
		ik->set_relax_scale(0.0);
		if (++straight_frames >= 100) {
			skin.keep_extended();
			ik->set_relax_scale(PlayerHandHoldIKModifier::relax_scale_default());
		}
	}
	if (Engine::get_singleton()->get_process_frames() % 6 == 0) {
		deformation_text = skin.has_extended() ? skin.deformation() : String("measuring the extended hand...");
	}
	return "\nhand deformation vs extended hand: " + deformation_text;
}

// The whole screen of the lab, with the pickup slider at --pick if it is given.
LabTask HandGrabLab::screen_picture(String p_path) {
	const String frame_wanted = lab_argument("--pick");
	co_await lab_physics_frames(this, 90);
	if (!frame_wanted.is_empty()) {
		pick_drag = true;
		pick_slider->set_value(frame_wanted.to_float());
		pick_drag = false;
	}
	co_await lab_physics_frames(this, 210);
	co_await picture(p_path);
	PlayerHandHoldIKModifier *ik = hand();
	UtilityFunctions::print("UI_SHOT saved ", p_path, " ", camera_text());
	String gaps, angles;
	const Dictionary tips = ik->get_debug_grip(), bends = ik->get__finger_angles();
	for (const char *digit : LAB_DIGITS) {
		if (tips.has(digit)) {
			gaps += vformat(" %s=%.1f", digit, (double)tips[digit] * 1000.0);
		}
		const Array joints = bends.get(digit, Array());
		PackedStringArray list;
		for (int64_t i = 0; i < joints.size(); i++) {
			list.push_back(vformat("%.0f", Math::rad_to_deg((double)joints[i])));
		}
		angles += vformat(" %s=%s", digit, String("/").join(list));
	}
	UtilityFunctions::print("UI_SHOT deformation: ", deformation_text);
	UtilityFunctions::print(vformat("UI_SHOT grip=%.2f real_shape=%s tip gaps (mm):%s | joint angles (deg):%s", ik->get__grip_amount(), ik->get__surface_real(), gaps, angles));
	get_tree()->quit();
}
