// The vault lab: the obstacles, and the other moves on the same floor (lab_climb_native.h).

#include "climb_props_native.h"
#include "lab_climb_native.h"
#include "player_balance_native.h"

#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
struct Obstacle {
	double height, depth;
	bool vaultable;
};
constexpr Obstacle OBSTACLES[] = { { 0.6, 0.3, true }, { 0.9, 0.3, true }, { 1.2, 0.4, true }, { 0.9, 1.0, true }, { 0.9, 2.0, false }, { 1.7, 0.4, false } };

struct Drop {
	double height;
	bool rolls;
	bool moving; // a direction held (a hard drop standing still: the crouch clip)
};
constexpr Drop DROPS[] = { { 3.4, true, true }, { 0.9, false, true }, { 4.5, true, true }, { 3.4, false, false } };

constexpr double ROPE_X = -30.0;
const double FACE_X = -Math_PI * 0.5; // the yaw that looks along +x
} // namespace

Vector3 ClimbVaultLab::camera_offset() const {
	return mode.is_empty() || mode == "slide" || mode == "land" ? Vector3(3.6, 0.5, 0.0) : Vector3(0.0, 0.6, 3.6);
}

void ClimbVaultLab::build() {
	for (const char *one : { "cover", "ledge", "zip", "bar", "swing", "rope", "pole", "slide", "land" }) {
		if (mode.is_empty() && (lab_flag(vformat("--%s-check", one)) || (String(one) == "swing" && lab_flag("--swing-climb")))) {
			mode = one;
		}
	}
	light();
	box(Vector3(0.0, -0.2, 0.0), Vector3(80.0, 0.4, 80.0));
	if (mode == "cover") {
		box(Vector3(-40.0, 0.6, 0.0), Vector3(8.0, 1.2, 0.4)); // a low wall, faces at z = +-0.2
	} else if (mode == "zip") {
		line = memnew(ClimbZipline);
		line->set_end(Vector3(12.0, -0.3, 0.0));
		add_child(line);
		line->set_position(Vector3(-30.0, 2.8, 0.0));
	} else if (mode == "ledge") {
		box(Vector3(-40.0, 1.2, 0.0), Vector3(8.0, 2.4, 0.4)); // a wall, faces at z = +-0.2
		box(Vector3(-40.0, 0.5, 0.55), Vector3(8.0, 1.0, 0.7)); // a ledge 0.7 m wide and 1 m up along its foot
	} else if (mode == "swing") {
		rope = memnew(ClimbRopeSwing);
		rope->length = lab_argument("--rope-length", "3.2").to_float(); // (a long rope: the playground's is 10 m)
		add_child(rope);
		rope->set_position(Vector3(ROPE_X, rope->length + (lab_flag("--rope-ground") ? 0.2 : 2.2), 0.0));
	} else if (mode == "bar") {
		ClimbMonkeyBars *bars = memnew(ClimbMonkeyBars);
		bars->set_end(Vector3(6.0, 0.0, 0.0));
		add_child(bars);
		bars->set_position(Vector3(-30.0, 2.75, 0.0));
	} else if (mode == "rope") {
		ClimbRope *hanging_rope = memnew(ClimbRope);
		hanging_rope->set_length(7.0);
		add_child(hanging_rope);
		hanging_rope->set_position(Vector3(-20.0, 7.0, 0.0));
	} else if (mode == "pole") {
		round_bar(Vector3(-20.0, 3.5, 0.0), 0.08, 7.0);
	}
	double x = 0.0;
	for (const Obstacle &one : OBSTACLES) {
		box(Vector3(x, one.height * 0.5, 0.0), Vector3(2.0, one.height, one.depth));
		x += 4.0;
	}
	add_player(Vector3());
}

LabTask ClimbVaultLab::play() {
	if (mode == "cover") {
		co_await cover();
	} else if (mode == "ledge") {
		co_await ledge();
	} else if (mode == "zip") {
		co_await zip();
	} else if (mode == "bar") {
		co_await bars();
	} else if (mode == "swing") {
		co_await swing();
	} else if (mode == "pole" || mode == "rope") {
		co_await pole();
	} else if (mode == "slide") {
		co_await slide();
	} else if (mode == "land") {
		co_await lands();
	} else if (lab_flag("--vault-check") || lab_flag("--video")) {
		co_await vaults();
	} else {
		place(Vector3(0.0, 0.05, 5.0)); // played by hand: in front of the first obstacle
	}
}

LabTask ClimbVaultLab::vaults() {
	PackedStringArray results;
	double x = 0.0;
	for (const Obstacle &one : OBSTACLES) {
		place(Vector3(x, 0.05, 5.0));
		x += 4.0;
		const int before = climb->vaults_made;
		frame = 0;
		co_await until(260, [&]() {
			move(0.0, -1.0);
			press("sprint");
		});
		const int vaulted = climb->vaults_made - before;
		const double z = player->get_global_position().z;
		results.push_back(vformat("%.1fx%.1f:%s", one.height, one.depth, vaulted > 0 ? "vault" : "blocked"));
		expect(one.vaultable ? vaulted == 1 && z < -one.depth * 0.5 - 0.2 : vaulted == 0,
				vformat("case %.1f m high %.1f m deep: vaults %d, z %.2f (expected %s)", one.height, one.depth, vaulted, z, one.vaultable ? "a vault and landing beyond" : "no vault"));
	}
	release("sprint");
	finish("VAULT_CHECK", String(" ").join(results));
}

LabTask ClimbVaultLab::lands() {
	PackedStringArray results;
	for (const Drop &one : DROPS) {
		place(Vector3(-6.0, one.height, 8.0));
		const int64_t rolls_before = player->landing_rolls, hard_before = player->hard_landings;
		frame = 0;
		co_await until(150, [&]() { move(0.0, one.moving ? -1.0 : 0.0); });
		const int64_t rolled = player->landing_rolls - rolls_before, hard = player->hard_landings - hard_before;
		results.push_back(vformat("%.1fm:%s", one.height, rolled > 0 ? "roll" : (hard > 0 ? "crouch" : "land")));
		expect(rolled == (one.rolls ? 1 : 0) && (one.moving || hard == 1), vformat("a drop of %.1f m: %d landing rolls (expected %s), %d hard landings", one.height, rolled, one.rolls ? "one" : "none", hard));
	}
	finish("LAND_CHECK", String(" ").join(results));
}

LabTask ClimbVaultLab::slide() {
	const auto bone = [&](const char *p_role) { return player->skeleton->find_bone(player->body->resolve_bone_name(p_role)); };
	const auto bone_at = [&](const char *p_role) { return player->skeleton->get_global_transform().xform(player->skeleton->get_bone_global_pose(bone(p_role)).origin); };
	double capsule_low = 9.0, mesh_gap = 0.0, feet_off = 0.0, hips_into = 0.0, hips_out = 0.0, from = 0.0;
	Quaternion hips_last;
	int ended = 0;
	co_await until(200, [&]() {
		move(0.0, -1.0);
		press("sprint");
		if (frame == 1) {
			place(Vector3(-10.0, 0.05, 10.0));
		} else if (frame == 50) {
			from = player->get_global_position().z;
			press("crouch");
		} else if (frame == 52) {
			release("crouch");
		}
		const bool sliding = climb->state == PlayerClimb::SLIDE;
		if (frame > 40) { // (the pelvis turning in one frame: the blend from the run into the slide, and from the slide out of it)
			const Quaternion hips = player->skeleton->get_bone_pose_rotation(bone("Hips"));
			const double turn = lab_degrees_between(hips_last, hips);
			if (sliding && ended == 0) {
				hips_into = MAX(hips_into, turn);
			}
			if (ended > 0 && frame <= ended + 40) {
				hips_out = MAX(hips_out, turn);
			}
			hips_last = hips;
		}
		if (!sliding) {
			if (climb->slides_made > 0 && ended == 0) {
				ended = frame;
			}
			return;
		}
		capsule_low = MIN(capsule_low, (double)player->capsule->get_height());
		const Vector3 hips = bone_at("Hips"), body = player->get_global_position(); // (the mesh must stay with the capsule: a clip that travels on its own runs ahead of it, then snaps back)
		mesh_gap = MAX(mesh_gap, (double)Vector2(hips.x - body.x, hips.z - body.z).length());
		if (frame > 80) { // (lying, once the blend is over: the feet lead in the way it slides, not to one side of it)
			const Vector3 feet = (bone_at("LeftFoot") + bone_at("RightFoot")) * 0.5, way(feet.x - hips.x, 0.0, feet.z - hips.z);
			if (way.length() > 0.2) {
				feet_off = MAX(feet_off, Math::abs(Math::rad_to_deg((double)climb->_slide_dir.signed_angle_to(way, Vector3(0, 1, 0)))));
			}
		}
	});
	const double along = from - player->get_global_position().z;
	expect(climb->slides_made == 1, vformat("%d slides (wanted 1)", climb->slides_made));
	expect(along >= 3.0, vformat("the run and slide covered only %.1f m after the key (wanted 3+)", along));
	expect(mesh_gap <= 0.7, vformat("the mesh's hips were %.2f m from the capsule in the slide (the clip travels on its own: they must stay together)", mesh_gap));
	expect(hips_into <= 12.0 && hips_out <= 6.0, vformat("the pelvis turned %.1f deg into the slide and %.1f out of it in one frame (limits 12 / 6: the blends are too short)", hips_into, hips_out));
	expect(feet_off > 0.0 || mesh_gap <= 0.0, "the feet direction was never measured");
	expect(feet_off <= 30.0, vformat("the body lies %.0f deg off the way it slides (the feet should lead)", feet_off));
	expect(capsule_low <= 1.4, vformat("the capsule stayed %.2f m high in the slide", capsule_low));
	expect(climb->state == PlayerClimb::FREE && player->capsule->get_height() >= 1.5, vformat("did not stand up after the slide (state %d, capsule %.2f)", climb->state, player->capsule->get_height()));
	finish("SLIDE_CHECK", vformat("slides=%d along=%.1f capsule_min=%.2f mesh_gap=%.2f feet_off=%.0f hips_into=%.1f hips_out=%.1f", climb->slides_made, along, capsule_low, mesh_gap, feet_off, hips_into, hips_out));
}

// Jump onto the pole (or the hanging rope), up, down, round it, and off with the action key.
LabTask ClimbVaultLab::pole() {
	double from = 0.0, top = 0.0, then = 0.0, hand_gap = 0.0;
	co_await until(1);
	place(Vector3(-20.0, 0.05, 0.9));
	co_await until(20);
	co_await tap("jump");
	co_await until(40, [&]() { move(0.0, 0.0); });
	expect(climb->state == PlayerClimb::POLE, vformat("did not take hold of the pole (state %d, %d poles)", climb->state, climb->poles_made));
	if (failures.is_empty()) {
		from = player->get_global_position().y;
		co_await until(400, [&]() {
			const Dictionary wrists = hands()->get_debug_wrist();
			if (frame > 70 && climb->state == PlayerClimb::POLE && wrists.has(StringName("left")) && !climb->_pole.is_empty()) { // (the wrists near the pole's surface)
				const Vector3 axis = climb->_pole["axis"];
				for (const char *side : { "left", "right" }) {
					const Vector3 wrist = at(wrists, StringName(side));
					hand_gap = MAX(hand_gap, Vector2(wrist.x - axis.x, wrist.z - axis.z).length() - (double)climb->_pole["radius"]);
				}
			}
			const double y = player->get_global_position().y;
			if (frame <= 190) {
				move(0.0, -1.0); // (up)
			} else if (frame <= 260) {
				move(0.0, 1.0); // (down)
				top = MAX(top, y);
			} else if (frame <= 320) {
				move(1.0, 0.0); // (round it)
				then = y;
			} else {
				move(0.0, 0.0);
			}
			if (frame == 330) {
				press("jump");
			} else if (frame == 332) {
				release("jump");
			}
		});
		expect(top - from >= 2.0, vformat("climbed only %.2f m up the pole", top - from));
		expect(then <= top - 0.8, vformat("did not come down (top %.2f, then %.2f)", top, then));
		expect(climb->state == PlayerClimb::FREE, vformat("did not let go of the pole (state %d)", climb->state));
		expect(hand_gap > 0.0, "the wrists were never measured against the pole");
		expect(hand_gap <= 0.3, vformat("a wrist was %.2f m off the pole's surface (the hands are floating)", hand_gap));
	}
	expect(mode == "pole" || !climb->_pole_clip.is_empty(), "the rope played no clip");
	finish("POLE_CHECK", vformat("rise=%.2f top=%.2f then=%.2f hand_gap=%.2f", top - from, top, then, hand_gap));
}

LabTask ClimbVaultLab::zip() {
	double from = 0.0;
	co_await until(1);
	place(Vector3(-29.5, 0.05, 0.0), FACE_X); // (under the line, a metre in from its start)
	co_await until(20);
	co_await tap("jump");
	co_await until(40);
	expect(climb->state == PlayerClimb::ZIP, vformat("did not take hold of the zipline (state %d)", climb->state));
	if (failures.is_empty()) {
		co_await until(41);
		from = player->get_global_position().x;
		co_await until(360);
		const double rode = player->get_global_position().x - from;
		expect(rode >= 8.0, vformat("rode only %.1f m along the line", rode));
		expect(climb->state == PlayerClimb::FREE, vformat("still on the line (state %d)", climb->state));
		expect(climb->ziplines_ridden == 1, vformat("%d rides", climb->ziplines_ridden));
	}
	finish("ZIP_CHECK", vformat("rode=%.1f x=%.1f", player->get_global_position().x - from, player->get_global_position().x));
}

// Ledge walk: standing on a 0.7 m ledge at the foot of a wall (the balance reads it as narrow), crouch takes it along the wall facing it, the left / right keys
// shuffle along it (1.7 m/s, it stays on the ledge), crouch again lets go.
LabTask ClimbVaultLab::ledge() {
	PlayerBalance *balance = Object::cast_to<PlayerBalance>((Object *)climb->balance);
	double lowest = INFINITY, from = 0.0;
	bool narrow = false;
	const auto step = [&]() {
		const Vector3 now = player->get_global_position();
		if (lab_flag("--ledge-trace") && frame % 10 == 0) {
			UtilityFunctions::print("LTRACE f", frame, " pos ", now, " floor ", player->is_on_floor(), " bal ", balance->balancing, " state ", climb->state);
		}
		if (frame >= 40) {
			lowest = MIN(lowest, (double)now.y);
		}
		move(frame > 80 && frame <= 200 ? 1.0 : 0.0, 0.0);
		if (frame == 60) {
			narrow = balance->balancing; // (read when the walk starts: the cover state then takes the body and resets it)
			press("crouch");
		} else if (frame == 220) {
			press("crouch");
		} else if (frame == 62 || frame == 222) {
			release("crouch");
		}
	};
	co_await until(1);
	place(Vector3(-40.0, 1.02, 0.55)); // (facing -z, toward the wall)
	climb->_cooldown = 0.8; // (it lands on the ledge from 2 cm: the wall's top edge must not be caught on the way)
	step();
	co_await until(80, step);
	expect(narrow, "the balance did not read the ledge as narrow");
	const bool walking = climb->state == PlayerClimb::COVER && climb->ledge_walks == 1;
	expect(walking, vformat("did not start the ledge walk (state %d, walks %d)", climb->state, climb->ledge_walks));
	if (walking) {
		expect(!player->_crouched, "crouched on the ledge walk");
		from = player->get_global_position().x;
		co_await until(201, step);
		const Vector3 now = player->get_global_position();
		expect(now.x - from >= 1.5, vformat("shuffled only %.2f m along the ledge (right key: +x wanted)", now.x - from));
		expect(Math::abs(now.z - 0.55) <= 0.15, vformat("off the ledge's middle: z %.2f", now.z));
		expect(climb->state == PlayerClimb::COVER, vformat("left the ledge walk by itself (state %d)", climb->state));
		co_await until(260, step);
		expect(climb->state == PlayerClimb::FREE, vformat("did not leave the ledge walk (state %d)", climb->state));
		expect(lowest >= 0.9, vformat("fell off the ledge (lowest y %.2f)", lowest));
	}
	free_keys();
	finish("LEDGE_CHECK", vformat("moved=%.2f lowest_y=%.2f z=%.2f", player->get_global_position().x - from, lowest, player->get_global_position().z));
}

// Monkey bars: jump up under the bar, hold forward (it moves 1.3 m/s along the bars, hanging below them), then crouch to drop.
LabTask ClimbVaultLab::bars() {
	double from = 0.0, moved = 0.0;
	int held = 0;
	co_await until(1);
	place(Vector3(-29.0, 0.05, 0.0), FACE_X);
	co_await until(20);
	co_await tap("jump");
	co_await until(40);
	expect(climb->state == PlayerClimb::BAR, vformat("did not take hold of the bars (state %d)", climb->state));
	if (failures.is_empty()) {
		from = player->get_global_position().x;
		held = 1;
		const auto count = [&]() { held += climb->state == PlayerClimb::BAR ? 1 : 0; };
		co_await until(41, count);
		move(0.0, -1.0);
		co_await until(200, count);
		moved = player->get_global_position().x - from;
		const double y = player->get_global_position().y;
		expect(moved >= 3.0 && moved <= 3.9, vformat("moved %.2f m along the bars in 2.65 s (1.3 m/s wanted: 3.0-3.9)", moved));
		expect(climb->state == PlayerClimb::BAR, vformat("let go of the bars by itself (state %d)", climb->state));
		expect(y >= 0.5 && y <= 1.0, vformat("hangs at y %.2f (want about 0.75, hands 2 m up)", y));
		move(0.0, 0.0);
		press("crouch");
		co_await until(203, count);
		release("crouch");
		co_await until(215, count);
		expect(climb->state == PlayerClimb::FREE, vformat("crouch did not drop it (state %d)", climb->state));
		expect(climb->bars_grabbed == 1, vformat("%d grabs", climb->bars_grabbed));
	}
	free_keys();
	finish("BAR_CHECK", vformat("moved=%.2f held_frames=%d", moved, held));
}

LabTask ClimbVaultLab::cover() {
	const double face = 0.2; // the wall's side
	co_await until(1);
	place(Vector3(-40.0, 0.05, 0.9)); // (facing -z, toward the wall)
	move(0.0, 0.0);
	co_await until(20);
	co_await tap("crouch");
	co_await until(40);
	expect(climb->state == PlayerClimb::COVER, vformat("did not take cover (state %d)", climb->state));
	if (failures.is_empty()) {
		const Vector3 from = player->get_global_position();
		expect(Math::abs(from.z - face - 0.42) <= 0.12, vformat("%.2f m from the wall in cover (0.42)", from.z - face));
		expect(player->_crouched, "not crouched in cover");
		co_await until(130, [&]() { move(1.0, 0.0); });
		co_await until(131);
		move(0.0, 0.0);
		const Vector3 now = player->get_global_position();
		expect(Math::abs(now.x - from.x) >= 1.2, vformat("slid only %.2f m along the wall", Math::abs(now.x - from.x)));
		expect(Math::abs(now.z - face - 0.42) <= 0.15, vformat("%.2f m from the wall after sliding (0.42)", now.z - face));
		co_await until(132);
		press("aim"); // (pop up over the wall)
		co_await until(145);
		expect(!player->_crouched && climb->cover_peeks == 1 && climb->state == PlayerClimb::COVER, vformat("aim in cover did not stand it up (crouched %s, peeks %d, state %d)", player->_crouched, climb->cover_peeks, climb->state));
		co_await until(146);
		release("aim");
		co_await until(149);
		expect(player->_crouched && climb->state == PlayerClimb::COVER, vformat("letting go of aim did not duck it back down (crouched %s)", player->_crouched));
		co_await until(150);
		co_await tap("crouch");
		co_await until(190);
		expect(climb->state == PlayerClimb::FREE && !player->_crouched, vformat("did not leave cover (state %d)", climb->state));
	}
	finish("COVER_CHECK", vformat("covers=%d", climb->covers_taken));
}

// How far a point is from the rope's line.
double ClimbVaultLab::from_rope(const Vector3 &p_point) const {
	const PackedVector3Array points = rope->positions();
	double nearest = INFINITY;
	for (int64_t i = 0; i + 1 < points.size(); i++) {
		nearest = MIN(nearest, (double)p_point.distance_to(Geometry3D::get_singleton()->get_closest_point_to_segment(p_point, points[i], points[i + 1])));
	}
	return nearest;
}

// How close the rope comes to the body's axis below the hands: it must not pass through it.
double ClimbVaultLab::rope_to_body() const {
	const PackedVector3Array points = rope->positions();
	const Vector3 feet = player->get_global_position(), low = feet + Vector3(0.0, 0.4, 0.0), high = feet + Vector3(0.0, 1.4, 0.0);
	double nearest = INFINITY;
	for (int64_t i = 0; i < points.size(); i++) {
		if (Math::abs(i - climb->_swing_pin) > 2 && points[i].y <= feet.y + 1.6) {
			nearest = MIN(nearest, (double)points[i].distance_to(Geometry3D::get_singleton()->get_closest_point_to_segment(points[i], low, high)));
		}
	}
	return nearest;
}

// Rope swing: jump up to the rope's free end, pump forward (the swing grows), let go at the bottom of a forward swing: it flies on beyond the rope's reach.
LabTask ClimbVaultLab::swing() {
	double peak = 0.0, land_x = 0.0, body_gap = INFINITY, tip_low = INFINITY, hand_gap = 0.0, theta = 0.0;
	int over = 0, samples = 0, let_go = 0;
	const auto watch = [&]() {
		if (climb->state != PlayerClimb::SWING) {
			return;
		}
		peak = MAX(peak, climb->swing_peak);
		body_gap = MIN(body_gap, rope_to_body());
		const PackedVector3Array points = rope->positions();
		tip_low = MIN(tip_low, (double)points[points.size() - 1].y);
		const Dictionary wrists = hands()->get_debug_wrist();
		if (frame > 100 && wrists.has(StringName("left"))) {
			for (const char *side : { "left", "right" }) {
				const double gap = from_rope(at(wrists, StringName(side)));
				hand_gap = MAX(hand_gap, gap);
				samples++;
				over += gap > 0.35 ? 1 : 0;
			}
		}
		if (frame > 300 && let_go == 0 && theta < 0.0 && climb->swing_theta >= 0.0) {
			press("jump"); // (the bottom of a forward swing: the fastest point)
			let_go = frame;
		}
		theta = climb->swing_theta;
	};
	co_await until(1);
	place(Vector3(ROPE_X, 0.05, 0.0), FACE_X); // (under the rope's free end, on the floor: the rope has a body, and a body placed inside it knocks it aside)
	co_await until(20, watch);
	press("jump");
	co_await until(22, watch);
	release("jump");
	co_await until(39, watch);
	co_await until(40);
	expect(climb->state == PlayerClimb::SWING, vformat("did not take hold of the rope (state %d)", climb->state));
	if (failures.is_empty()) {
		move(0.0, -1.0);
		if (lab_flag("--swing-climb")) {
			co_await swing_climb();
			co_return;
		}
		press("sprint"); // (sprint + forward pumps the swing; forward alone climbs the rope)
		watch();
		co_await until(700, [&]() {
			watch();
			if (let_go > 0 && frame == let_go + 2) {
				release("jump");
			} else if (let_go > 0 && frame == let_go + 3) {
				expect(climb->state == PlayerClimb::FREE, vformat("did not let go (state %d)", climb->state));
				expect(flat_speed() >= 1.5, vformat("let go with no speed (%.2f m/s)", flat_speed()));
				expect(peak >= 0.45, vformat("the swing only reached %.2f rad (pumping should grow it past 0.45)", peak));
				free_keys();
			}
		});
		land_x = player->get_global_position().x;
		expect(let_go > 0, "never reached the bottom of a forward swing to let go");
		expect(Math::abs(land_x - ROPE_X) >= 2.0, vformat("landed %.1f m from the rope (the swing carried it nowhere)", Math::abs(land_x - ROPE_X)));
	}
	free_keys();
	if (lab_flag("--rope-ground")) {
		expect(body_gap >= 0.2, vformat("the rope passes %.2f m from the body's axis (clips it)", body_gap));
		expect(tip_low <= 0.6, vformat("the rope's end hangs at y %.2f (it should reach the ground)", tip_low));
	}
	// (a few frames at the turn of the swing may lag; the hands must be on the rope the rest of the time)
	expect(samples == 0 || (over <= samples * 0.05 && hand_gap <= 0.6), vformat("the wrists were over 0.35 m from the rope in %d of %d frames (worst %.2f m): the hands are floating", over, samples, hand_gap));
	finish("SWING_CHECK", vformat("peak=%.2f land_x=%.1f swings=%d rope_to_body=%.2f rope_end_y=%.2f hand_gap=%.3f", peak, land_x, climb->swings_made, body_gap, tip_low, hand_gap));
}

// `--swing-climb`: forward alone climbs the rope (shorter, higher, hardly any swing), back goes down it, the action key lets go.
LabTask ClimbVaultLab::swing_climb() {
	double peak = climb->swing_peak;
	const auto watch = [&]() {
		if (climb->state == PlayerClimb::SWING) {
			peak = MAX(peak, climb->swing_peak);
		}
	};
	co_await until(41, watch);
	const double length = climb->swing_length, y = player->get_global_position().y;
	co_await until(160, watch);
	const double shorter = climb->swing_length, rose = player->get_global_position().y - y;
	expect(length - shorter >= 1.0, vformat("climbed only %.2f m of rope (from %.2f to %.2f m below the anchor)", length - shorter, length, shorter));
	expect(rose >= 1.0, vformat("rose only %.2f m", rose));
	expect(peak <= 0.6, vformat("swung %.2f rad while climbing (it should hang almost still)", peak));
	expect(climb->swing_climbing, "not reported as climbing");
	move(0.0, 1.0); // (down)
	co_await until(215, watch);
	expect(climb->swing_length - shorter >= 0.5, vformat("came down only %.2f m", climb->swing_length - shorter));
	move(0.0, 0.0);
	press("jump");
	co_await until(217, watch);
	release("jump");
	co_await until(225, watch);
	expect(climb->state == PlayerClimb::FREE, vformat("did not let go (state %d)", climb->state));
	finish("SWING_CLIMB_CHECK", vformat("climbed=%.2f rose=%.2f swing=%.2f", length - shorter, player->get_global_position().y - y, peak));
}
