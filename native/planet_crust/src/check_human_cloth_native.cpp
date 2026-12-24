// The checks of the simulated clothes (check_humans_native.h).

#include "check_humans_native.h"

#include "cloth_setup_native.h"
#include "human_rig_native.h"
#include "lab_human_rig_native.h"
#include "lab_human_tools_native.h"
#include "outfit_fit_math_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/rd_shader_file.hpp>
#include <godot_cpp/classes/rd_shader_spirv.hpp>
#include <godot_cpp/classes/rd_texture_format.hpp>
#include <godot_cpp/classes/rd_texture_view.hpp>
#include <godot_cpp/classes/rd_uniform.hpp>
#include <godot_cpp/classes/rendering_device.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <vector>

using namespace godot;

namespace {

LabSignal frame_drawn() { return LabSignal(RenderingServer::get_singleton(), "frame_post_draw"); }

Array bone_poses(const Skeleton3D *p_skeleton) {
	Array poses;
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		poses.append(p_skeleton->get_bone_global_pose(bone));
	}
	return poses;
}

double mean(const std::vector<double> &p_values) {
	double total = 0.0;
	for (double value : p_values) {
		total += value;
	}
	return total / p_values.size();
}

std::vector<Vector3> points(const PackedFloat32Array &p_data) {
	std::vector<Vector3> out(p_data.size() / 4);
	for (size_t i = 0; i < out.size(); i++) {
		out[i] = lab_vec4(p_data, i);
	}
	return out;
}

// How far a point is outside (+) or inside (-) the nearest of a list of triangles.
double signed_distance(const Vector3 &p_point, const std::vector<Vector3> &p_triangles) {
	double best = INFINITY, value = INFINITY;
	for (size_t i = 0; i + 2 < p_triangles.size(); i += 3) {
		const Vector3 a = p_triangles[i], b = p_triangles[i + 1], c = p_triangles[i + 2];
		if (p_point.distance_squared_to(p_point.clamp(a.min(b).min(c), a.max(b).max(c))) > best) {
			continue;
		}
		const Vector3 nearest = OutfitFitGeometry::closest_point_on_triangle(p_point, a, b, c);
		const double distance = p_point.distance_squared_to(nearest);
		if (distance < best) {
			best = distance;
			value = (p_point - nearest).dot((b - a).cross(c - a).normalized());
		}
	}
	return value;
}

} // namespace

LabTask ClothNormalsCheck::play() {
	verdict = "CLOTH_NORMALS_CHECK";
	RenderingDevice *rd = RenderingServer::get_singleton()->create_local_rendering_device();
	if (rd == nullptr) {
		check(false, "RenderingDevice required");
		finish();
		co_return;
	}
	const Ref<RDShaderFile> file = lab_load<RDShaderFile>("res://addons/godot_gpu_cloth/shaders/compute/cloth_output.glsl");
	const RID shader = rd->shader_create_from_spirv(file->get_spirv());
	const RID pipeline = rd->compute_pipeline_create(shader);
	// the same facing, different triangle areas; also an actual degenerate triangle
	const Vector3 direction = Vector3(0.3, -0.4, 0.5).normalized();
	PackedFloat32Array normals;
	for (double scale : { 1.0, 0.0001, 0.000001, 0.00000001, 0.0 }) {
		const Vector3 n = direction * (real_t)scale;
		for (double value : { (double)n.x, (double)n.y, (double)n.z, 0.0 }) {
			normals.push_back(value);
		}
	}
	const int count = normals.size() / 4;
	PackedByteArray positions;
	positions.resize(count * 16);
	positions.fill(0);
	PackedInt32Array counts, offsets;
	for (int i = 0; i < count; i++) {
		counts.push_back(1);
		offsets.push_back(i);
	}
	const PackedByteArray contents[] = { positions, normals.to_byte_array(), counts.to_byte_array(), offsets.to_byte_array(), offsets.to_byte_array() };
	std::vector<RID> resources; // five buffers, then the positions and normals images
	for (const PackedByteArray &data : contents) {
		resources.push_back(rd->storage_buffer_create(data.size(), data));
	}
	Ref<RDTextureFormat> format;
	format.instantiate();
	format->set_width(count);
	format->set_height(1);
	format->set_format(RenderingDevice::DATA_FORMAT_R32G32B32A32_SFLOAT);
	format->set_usage_bits(RenderingDevice::TEXTURE_USAGE_STORAGE_BIT | RenderingDevice::TEXTURE_USAGE_CAN_COPY_FROM_BIT);
	for (int i = 0; i < 2; i++) {
		Ref<RDTextureView> view;
		view.instantiate();
		resources.push_back(rd->texture_create(format, view));
	}
	TypedArray<Ref<RDUniform>> uniforms;
	for (int i = 0; i < (int)resources.size(); i++) {
		Ref<RDUniform> uniform;
		uniform.instantiate();
		uniform->set_binding(i);
		uniform->set_uniform_type(i < 5 ? RenderingDevice::UNIFORM_TYPE_STORAGE_BUFFER : RenderingDevice::UNIFORM_TYPE_IMAGE);
		uniform->add_id(resources[i]);
		uniforms.append(uniform);
	}
	const RID uniform_set = rd->uniform_set_create(uniforms, shader, 0);
	PackedByteArray push;
	push.resize(16);
	push.fill(0);
	push.encode_u32(0, count);
	push.encode_u32(4, count);
	const int64_t list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, pipeline);
	rd->compute_list_bind_uniform_set(list, uniform_set, 0);
	rd->compute_list_set_push_constant(list, push, push.size());
	rd->compute_list_dispatch(list, 1, 1, 1);
	rd->compute_list_end();
	rd->submit();
	rd->sync();
	const PackedFloat32Array output = rd->texture_get_data(resources[6], 0).to_float32_array();
	for (int i = 0; i < count; i++) {
		const Vector3 actual = lab_vec4(output, i), expected = i < count - 1 ? direction : Vector3(0, 1, 0);
		check(actual.is_finite() && actual.distance_to(expected) <= 0.0001, vformat("sample %d got %s expected %s", i, actual, expected));
	}
	// what depends on the buffers and textures goes before them, as the solver frees its own
	rd->free_rid(uniform_set);
	rd->free_rid(pipeline);
	rd->free_rid(shader);
	for (const RID &resource : resources) {
		rd->free_rid(resource);
	}
	memdelete(rd);
	finish();
}

// --- a garment's buffers ---

void ClothBufferCheck::_bind_methods() {
	ADD_SIGNAL(MethodInfo("sampled"));
}

LabSignal ClothBufferCheck::sample(GPUClothSolver *p_solver) {
	RenderingServer::get_singleton()->call_on_render_thread(callable_mp(this, &ClothBufferCheck::read).bind(p_solver));
	return LabSignal(this, "sampled");
}

void ClothBufferCheck::read(Object *p_solver) {
	const GPUClothSolver *solver = Object::cast_to<GPUClothSolver>(p_solver);
	cloth = lab_cloth_buffer(solver, solver->peek_positions_buffer());
	body = lab_cloth_buffer(solver, solver->peek_collider_tri_buffer());
	targets = lab_cloth_buffer(solver, solver->peek_skinned_targets_buffer());
	call_deferred("emit_signal", "sampled");
}

LabTask ClothSleeveMotionCheck::play() {
	verdict = "CLOTH_MOTION_CHECK";
	HumanRigLab *lab = lab_scene<HumanRigLab>("res://tests/manual/humans/human_rig_lab.tscn");
	lab->cloth = true;
	add_child(lab);
	co_await lab_physics_frames(this, MAX(30, (int)lab_argument("--sample-frame", "90").to_int()));
	co_await frame_drawn();
	get_tree()->set_pause(true);
	GPUClothSolver *solver = Object::cast_to<GPUClothSolver>(ClothSetup::sleeve_solver(lab->cloth_root->get_children()));
	const std::vector<Vector3> expected = points(HumanRig::skin_cloth_arms(solver->peek_native_collider_data(), bone_poses(lab->skeleton)).to_float32_array());
	co_await sample(solver);
	const std::vector<Vector3> now = points(cloth), triangles = points(body), wanted = points(targets);
	double frame_gap = triangles.size() < expected.size() ? INFINITY : 0.0;
	for (size_t i = 0; i < MIN(expected.size(), triangles.size()); i++) {
		frame_gap = MAX(frame_gap, (double)expected[i].distance_to(triangles[i]));
	}
	UtilityFunctions::print("CLOTH_MOTION body pose GPU/CPU gap mm ", frame_gap * 1000.0);
	const PackedFloat32Array weights = solver->peek_debug_cloth_weights();
	const PackedInt32Array indices = solver->peek_welded_indices();
	double min_vertex = INFINITY, min_center = INFINITY;
	int vertices_inside = 0, centers_inside = 0, tested_faces = 0;
	for (size_t i = 0; i < now.size(); i++) {
		if (weights[i] < 0.999) {
			continue;
		}
		const double distance = signed_distance(now[i], triangles);
		min_vertex = MIN(min_vertex, distance);
		if (distance < -0.001 && ++vertices_inside <= 10) {
			UtilityFunctions::print(vformat("CLOTH_MOTION inward particle %d travel_mm %.3f target_mm %.3f", (int64_t)i, now[i].distance_to(wanted[i]) * 1000.0, signed_distance(wanted[i], triangles) * 1000.0));
		}
	}
	for (int64_t i = 0; i + 2 < indices.size(); i += 3) {
		const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
		if (MIN(weights[a], MIN(weights[b], weights[c])) < 0.999) {
			continue;
		}
		const Vector3 pa = now[a], pb = now[b], pc = now[c];
		for (const Vector3 &p : { (pa + pb + pc) / 3.0, (pa + pb) * 0.5, (pb + pc) * 0.5, (pc + pa) * 0.5 }) {
			const double distance = signed_distance(p, triangles);
			min_center = MIN(min_center, distance);
			centers_inside += distance < -0.001;
		}
		tested_faces++;
	}
	UtilityFunctions::print(vformat("CLOTH_MOTION vertex min mm %.3f inside %d face/edge min mm %.3f inside %d faces %d", min_vertex * 1000.0, vertices_inside, min_center * 1000.0, centers_inside, tested_faces));
	// The rendered surface sits 1 mm outside the simulated one. The faces' interiors too: safe vertices alone missed the original 3.86 mm elbow clip.
	check(frame_gap < 0.0001, "the body the GPU has is not the body's pose");
	check(vertices_inside == 0 && centers_inside == 0, "the sleeve goes through the arm");
	check(tested_faces > 100, "too few faces tested");
	finish();
}

LabTask ClothSleeveProbe::play() {
	verdict = "CLOTH_SLEEVE_CHECK";
	HumanRigLab *lab = lab_scene<HumanRigLab>("res://tests/manual/humans/human_rig_lab.tscn");
	lab->cloth = true;
	lab->distance = 1.6;
	add_child(lab);
	lab->capture_path = ""; // (this probe owns the capture and the exit)
	co_await lab_physics_frames(this, 150);
	co_await frame_drawn();
	GPUClothSolver *solver = Object::cast_to<GPUClothSolver>(ClothSetup::sleeve_solver(lab->cloth_root->get_children()));
	co_await sample(solver);
	measure(solver, lab->mesh, lab->skeleton);
	const Array poses = bone_poses(lab->skeleton);
	const uint64_t started = Time::get_singleton()->get_ticks_usec();
	for (int i = 0; i < 100; i++) {
		HumanRig::skin_cloth_arms(solver->peek_native_collider_data(), poses);
	}
	UtilityFunctions::print(vformat("SLEEVE_PROBE native packing ms %.3f", (Time::get_singleton()->get_ticks_usec() - started) / 100000.0));
	const String capture = lab_argument("--capture");
	if (!capture.is_empty()) {
		get_viewport()->get_texture()->get_image()->save_png(capture);
	}
	finish();
}

void ClothSleeveProbe::measure(const GPUClothSolver *p_solver, const MeshInstance3D *p_body, const Skeleton3D *p_skeleton) {
	const Array arrays = p_body->get_mesh()->surface_get_arrays(0);
	const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX], normals = arrays[Mesh::ARRAY_NORMAL];
	const Node3D *space = p_solver->peek_ref_node();
	const Transform3D body_to_ref = space->get_global_transform().affine_inverse() * p_body->get_global_transform();
	const Vector3 up = space->get_global_basis().inverse().xform(Vector3(0, 1, 0));
	const std::vector<Vector3> now = points(cloth);
	const PackedVector3Array rest = p_solver->peek_welded_positions();
	const PackedInt32Array indices = p_solver->peek_welded_indices();
	const PackedFloat32Array weights = p_solver->peek_debug_cloth_weights();
	const double offset = p_solver->get_cloth_render_offset();
	static const char *const SEGMENTS[][3] = { { "Left", "Arm", "ForeArm" }, { "Left", "ForeArm", "Hand" }, { "Right", "Arm", "ForeArm" }, { "Right", "ForeArm", "Hand" } };
	for (const auto &names : SEGMENTS) {
		const String segment = String(names[0]) + names[1];
		const Vector3 a = p_skeleton->get_bone_global_rest(p_skeleton->find_bone("mixamorig_" + segment)).origin;
		const Vector3 axis = p_skeleton->get_bone_global_rest(p_skeleton->find_bone(String("mixamorig_") + names[0] + names[2])).origin - a;
		const double first = String(names[1]) == "Arm" ? 0.2 : 0.0;
		std::vector<double> gaps, movements, held, ray_gaps;
		for (int64_t v = 0; v < vertices.size(); v++) {
			const Vector3 p = body_to_ref.xform(vertices[v]), n = body_to_ref.basis.xform(normals[v]).normalized();
			const double along = (p - a).dot(axis) / axis.length_squared();
			if (along < first || along > 0.95 || n.dot(up) < 0.6 || p.distance_to(a + axis * (real_t)along) > 0.12) {
				continue;
			}
			int64_t nearest = -1;
			double closest = INFINITY;
			for (int64_t i = 0; i < rest.size(); i++) {
				const double distance = p.distance_squared_to(rest[i]);
				if (distance < closest) {
					closest = distance;
					nearest = i;
				}
			}
			gaps.push_back((now[nearest] - p).dot(n) + offset);
			movements.push_back(now[nearest].distance_to(rest[nearest]));
			held.push_back(weights[nearest]);
			double ray_gap = INFINITY;
			for (int64_t t = 0; t + 2 < indices.size(); t += 3) {
				const Vector3 ta = now[indices[t]], tb = now[indices[t + 1]], tc = now[indices[t + 2]];
				if ((-(tb - ta).cross(tc - ta).normalized()).dot(n) < 0.3) {
					continue;
				}
				// in centimetres around the ray's origin: the engine's absolute epsilon misses small refined triangles in metres
				const Variant hit = Geometry3D::get_singleton()->segment_intersects_triangle(-n * 5.0, n * 8.0, (ta - p) * 100.0, (tb - p) * 100.0, (tc - p) * 100.0);
				if (hit.get_type() == Variant::VECTOR3) {
					const double gap = Vector3(hit).dot(n) / 100.0;
					ray_gap = Math::abs(gap) < Math::abs(ray_gap) ? gap : ray_gap;
				}
			}
			if (Math::is_finite(ray_gap)) {
				ray_gaps.push_back(ray_gap + offset);
				if (ray_gap + offset < -0.002) {
					UtilityFunctions::print("SLEEVE_PROBE inward ", segment, " along ", along, " gap_mm ", (ray_gap + offset) * 1000.0);
				}
			}
		}
		check(!gaps.empty(), "no samples: " + segment);
		if (gaps.empty()) {
			continue;
		}
		UtilityFunctions::print(vformat("SLEEVE_PROBE %s samples %d top_gap_mm %.1f movement_mm %.1f weight %.2f", segment, (int64_t)gaps.size(), mean(gaps) * 1000.0, mean(movements) * 1000.0, mean(held)));
		check(!ray_gaps.empty(), "no ray hits on " + segment);
		if (ray_gaps.empty()) {
			continue;
		}
		const double least = *std::min_element(ray_gaps.begin(), ray_gaps.end()), average = mean(ray_gaps);
		UtilityFunctions::print(vformat("SLEEVE_PROBE %s ray_samples %d ray_gap_mean_mm %.1f ray_gap_min_mm %.1f", segment, (int64_t)ray_gaps.size(), average * 1000.0, least * 1000.0));
		check(average <= 0.012 && least >= -0.001 && ray_gaps.size() >= gaps.size() * 0.6, segment);
	}
}

// --- the body lab's garments ---

LabTask HumanClothCheck::settle() {
	co_await lab_seconds(this, 0.8);
	co_await frame_drawn();
}

LabTask HumanClothCheck::play() {
	verdict = "HUMAN_CLOTH_CHECK";
	lab = lab_scene<Node3D>("res://tests/manual/humans/human_body_lab.tscn");
	lab->set("_background", "Studio"); // (the forest preview has its own GPU caches)
	add_child(lab);
	const auto underwear_shown = [this]() { return Object::cast_to<MeshInstance3D>((Object *)lab->get("_underwear_mesh"))->is_visible(); };
	const auto no_rig = [this]() { return (Object *)lab->get("_cloth_rig") == nullptr; };
	co_await settle();
	check_running("initial male");
	check_settings("initial male");
	lab->set("_cloth_sim", false);
	lab->call("_restart_cloth");
	co_await settle();
	check(no_rig(), "simulation off releases rig");
	const Array still = lab->get("_garment_meshes");
	for (int64_t i = 0; i < still.size(); i++) {
		check(Object::cast_to<MeshInstance3D>((Object *)still[i])->is_visible(), "static garments restored");
	}
	lab->set("_cloth_sim", true);
	lab->call("_restart_cloth");
	co_await settle();
	check_running("simulation re-enabled");
	// (this used to leave the simulated shirt and trousers visible over the underwear)
	const Array clothes = Array(lab->get("_clothes_list")).duplicate();
	check(clothes.has("villager") && clothes.back() == Variant("Underwear"), vformat("the outfits from the folder, then Underwear: %s", clothes));
	lab->call("_on_clothes_selected", clothes.find("Underwear"));
	co_await settle();
	check(no_rig(), "underwear releases rig");
	check(Array(lab->get("_cloth_solvers")).is_empty(), "underwear releases solvers");
	check(underwear_shown(), "underwear visible");
	lab->call("_on_clothes_selected", clothes.find("villager"));
	co_await settle();
	check_running("villager restored");
	// every outfit in the folder loads and runs (one static mesh and one solver per garment)
	for (const String &outfit : ClothSetup::outfit_names()) {
		lab->call("_on_clothes_selected", clothes.find(outfit));
		co_await settle();
		check_running("outfit " + outfit);
	}
	lab->call("_on_clothes_selected", clothes.find("villager"));
	co_await settle();
	// an outfit listed before its garments are built: a warning and the underwear
	const String unbuilt = ClothSetup::outfits_dir() + String("zz_unbuilt_check.json");
	Ref<FileAccess> file = FileAccess::open(unbuilt, FileAccess::WRITE);
	file->store_string("{\"name\": \"zz_unbuilt_check\", \"garments\": [\"shirt\"]}");
	file->close();
	lab->set("_clothes_list", Array());
	lab->set("_clothes", "zz_unbuilt_check");
	lab->call("_load_clothes");
	co_await settle();
	check(lab->get("_clothes") == Variant("Underwear"), vformat("an unbuilt outfit falls back to the underwear (got %s)", lab->get("_clothes")));
	check(underwear_shown(), "an unbuilt outfit shows the underwear");
	DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(unbuilt));
	lab->set("_clothes_list", Array());
	lab->set("_clothes", "villager");
	lab->call("_load_clothes");
	co_await settle();
	for (String gender : { "Female", "Male" }) {
		lab->call("_on_gender_button", gender);
		co_await settle();
		check_running(gender);
		for (String shape : { "_height", "_weight", "_muscle" }) {
			for (double amount : { -1.0, 1.0 }) {
				lab->set(shape, amount);
				lab->call("_apply");
				co_await settle();
				const String label = vformat("%s %s %+.1f", gender, shape == "_height" ? String("height") : shape, amount);
				check_running(label);
				co_await check_layers(label);
			}
			lab->set(shape, 0.0);
		}
	}
	lab->queue_free();
	co_await settle();
	finish();
}

// At rest no garment's points are inside the garment under it (measured on the render thread).
LabTask HumanClothCheck::check_layers(String p_label) {
	co_await lab_seconds(this, 1.0);
	RenderingServer::get_singleton()->call_on_render_thread(callable_mp_static(&lab_cloth_overlap::count_inside).bind(Array(lab->get("_cloth_solvers"))));
	co_await frame_drawn();
	co_await frame_drawn();
	check(lab_cloth_overlap::last_inside == 0, p_label + vformat(": %d points inside the layer under them; deepest: %s", lab_cloth_overlap::last_inside, lab_cloth_overlap::last_worst()));
}

void HumanClothCheck::check_running(const String &p_label) {
	const Array solvers = lab->get("_cloth_solvers"), garments = lab->get("_garment_meshes"), pieces = lab->get("_cloth_pieces");
	const Array recipes = Dictionary(lab->get("_outfit")).get("garments", Array());
	int simulated = 0;
	for (int64_t i = 0; i < recipes.size(); i++) {
		simulated += ClothSetup::is_simulated(recipes[i]);
	}
	check(garments.size() >= 1 && solvers.size() == simulated, p_label + vformat(": one solver per simulated garment (%d solvers, %d simulated)", solvers.size(), simulated));
	for (int64_t i = 0; i < solvers.size(); i++) {
		const GPUClothSolver *solver = Object::cast_to<GPUClothSolver>((Object *)solvers[i]);
		check(solver->peek_gpu_init_done(), p_label + String(": GPU initialized"));
		if (Array(Dictionary(solver->get_meta("garment", Dictionary())).get("covers", Array())).has("forearm")) {
			check(!solver->peek_native_collider_data().is_empty(), p_label + String(": native arm contact"));
		}
		check((bool)solver->peek_surf_mat()->get_shader_parameter("gpu_driven"), p_label + String(": GPU material drawn"));
	}
	for (int64_t i = 0; i < pieces.size(); i++) {
		check(Object::cast_to<MeshInstance3D>((Object *)pieces[i])->is_visible(), p_label + String(": simulated garment visible"));
	}
	for (int64_t i = 0; i < garments.size(); i++) {
		const bool moves = i < recipes.size() && ClothSetup::is_simulated(recipes[i]);
		check(Object::cast_to<MeshInstance3D>((Object *)garments[i])->is_visible() != moves, p_label + String(moves ? ": static hidden" : ": a garment not simulated (footwear) stays drawn"));
	}
	UtilityFunctions::print("HUMAN_CLOTH_CHECK state ", p_label);
}

// The solver settings come from each garment (ClothSetup): exact arm contact where it covers the forearms, full shin capsules where it covers the shins, the
// lopsided pelvis and upper-spine capsules shrunk, flipped normals, and every garment a peer of every other.
void HumanClothCheck::check_settings(const String &p_label) {
	const Array solvers = lab->get("_cloth_solvers");
	for (int64_t i = 0; i < solvers.size(); i++) {
		const GPUClothSolver *solver = Object::cast_to<GPUClothSolver>((Object *)solvers[i]);
		const auto expect = [&](bool p_ok, const char *p_what) { check(p_ok, vformat("%s: %s %s", p_label, solver->get_name(), p_what)); };
		expect(solver->has_meta("garment"), "knows its garment");
		if (!solver->has_meta("garment")) {
			continue;
		}
		const Array covers = Dictionary(solver->get_meta("garment")).get("covers", Array());
		const Dictionary capsules = solver->get_auto_collider_bone_overrides();
		expect(solver->get_flip_normals(), "flipped normals");
		expect(capsules.get("mixamorig_Hips", Variant()) == Variant(Vector2(0.0, 0.1)), "pelvis capsule shrunk");
		expect(capsules.get("mixamorig_Spine2", Variant()) == Variant(Vector2(0.0, 0.1)), "upper spine capsule shrunk");
		expect(solver->get_peer_cloth_solvers().size() == solvers.size() - 1, "peers with every other garment");
		if (covers.has("forearm")) {
			expect(!solver->peek_native_collider_data().is_empty(), "exact arm contact");
			expect(Math::is_equal_approx(solver->get_cloth_render_offset(), 0.001), "render offset 1 mm");
		} else {
			expect(Math::is_equal_approx(solver->get_cloth_render_offset(), 0.004), "render offset 4 mm");
		}
		if (covers.has("shin")) {
			expect(capsules.get("mixamorig_LeftLeg", Variant()) == Variant(Vector2(0.85, 1.0)), "full shin capsules");
		}
	}
}
