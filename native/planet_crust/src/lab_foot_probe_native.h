#pragma once

// The foot IK lab's per-frame instrumentation (it was GDScript in the general playground): the contact markers on each shoe, the measurements behind them and the
// trace row written every frame. Native because a debugger attached to the game (every Play from the editor) made the script cost ~60 ms a frame: 15 fps.

#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <deque>

namespace godot {

class LabFootProbe : public Node3D {
	GDCLASS(LabFootProbe, Node3D)

	Object *v2 = nullptr;
	Node3D *player = nullptr;
	bool replaying = false, step_log = false;
	String mode = "live", run_id, trace_path;
	int max_lines = 2000, captured = 0;
	std::deque<String> lines;

	Dictionary marker_base, last_tip_event, mid_ray, ray_bars, side_tags, side_material;
	Dictionary toe_spheres, heel_spheres, edge_spheres;
	Ref<ImmediateMesh> sole_lines;
	Ref<StandardMaterial3D> sole_line_material, material_touch, material_air;

	Skeleton3D *skeleton() const;
	Variant dget(const char *p_property, const StringName &p_side, const Variant &p_default) const;
	Dictionary leg_of(const StringName &p_side) const;
	Object *sole_of(const StringName &p_side) const;
	double ankle_height() const;
	uint32_t ground_mask() const;
	Dictionary ray(const Vector3 &p_from, const Vector3 &p_to) const;
	Ref<StandardMaterial3D> unshaded(const Color &p_color) const;
	MeshInstance3D *marker(const Ref<Mesh> &p_mesh);

	bool grounded(const StringName &p_side, double p_surface_under_tip) const;
	Variant sole_line_min(const StringName &p_side) const;
	Vector3 sole_lowest_point(const StringName &p_side) const;
	Array sole_lowest_live(const StringName &p_side) const;
	double sole_supported(const StringName &p_side) const;
	double toe_wall_depth(const StringName &p_side) const;
	double toe_gap_ahead(const StringName &p_side) const;
	void capture_marker_base(const StringName &p_side);
	void update_sole_lines();
	void draw_thick_ray(const StringName &p_side, const Dictionary &p_ray);
	void report_tip_event(const StringName &p_side, const Dictionary &p_tip);
	void print_contacts();

	Dictionary motion_fields() const;
	Dictionary body_fields() const;
	Dictionary solve_fields(const StringName &p_side) const;
	Dictionary describe_pose(const StringName &p_side, const Vector3 &p_forward) const;
	void write_line(const String &p_line);

protected:
	static void _bind_methods();

public:
	void setup(Object *p_player, Object *p_v2, const String &p_trace_path, int p_max_lines, const String &p_run_id, const String &p_mode);
	void capture();

	void build_markers();
	bool has_markers() const { return !toe_spheres.is_empty(); }
	void update_markers();

	Transform3D pub(int p_bone) const;
	double surface_above(const Vector3 &p_point) const;
	Vector3 tip_point(const StringName &p_side) const;
	Vector3 heel_point(const StringName &p_side) const;
	Variant heel_clearance(const StringName &p_side) const;
	bool overhangs(const StringName &p_side, double p_point_surface) const;
	Dictionary tip_state(const StringName &p_side) const;
	double rel(const StringName &p_side, const String &p_key, double p_raw) const;
	Array edge_points(const StringName &p_side) const;
	double edge_clearance(const Vector3 &p_point) const;
	double mesh_clearance(const StringName &p_side) const;
	Dictionary mid_sole_ray(const StringName &p_side, const Vector3 &p_heel, const Vector3 &p_tip) const;
	double mid_ray_distance(const StringName &p_side) const;

	void set_replaying(bool p_value) { replaying = p_value; }
	bool get_replaying() const { return replaying; }
	void set_step_log(bool p_value) { step_log = p_value; }
	bool get_step_log() const { return step_log; }
	Ref<ImmediateMesh> get_sole_lines() const { return sole_lines; }
	Ref<StandardMaterial3D> get_sole_line_material() const { return sole_line_material; }
	Ref<StandardMaterial3D> get_tip_material_touch() const { return material_touch; }
	Ref<StandardMaterial3D> get_tip_material_air() const { return material_air; }
	Dictionary get_side_material() const { return side_material; }
};

} // namespace godot
