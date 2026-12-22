// CharacterEditor: Build Custom Rig, bones placed by clicking on a mesh.
#include "character_editor_native.h"

#include "character_catalog_native.h"
#include "character_editor_autorigger_native.h"

#include <godot_cpp/classes/margin_container.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>

using namespace godot;

namespace {

const Color AXIS_COLORS[3] = { Color(0.95, 0.25, 0.22), Color(0.3, 0.9, 0.38), Color(0.25, 0.55, 1.0) };
const char *AXES[3] = { "X", "Y", "Z" };

void free_rows(Node *p_node) {
	const TypedArray<Node> children = p_node->get_children();
	for (int64_t i = 0; i < children.size(); i++) {
		Object *child = children[i];
		child->call("free");
	}
}

} // namespace

// ---- Build Custom Rig -------------------------------------------------------------------------------------------------------------------------------------------
// custom_bones is the record of what was placed ({name, parent, origin} in the skeleton's space, parents first). Skeleton3D cannot rename or remove a bone, so
// any such edit builds a fresh one from the record.

void CharacterEditor::setup_custom_rig() {
	custom_rig_builder = Object::cast_to<VBoxContainer>(get_node_or_null(NodePath("UI/Panel/PanelScroll/Margin/VBox/RigSection/CustomRigBuilder")));
	build_custom_rig_button = Object::cast_to<Button>(get_node_or_null(NodePath("UI/Panel/PanelScroll/Margin/VBox/RigSection/ExternalActions/BuildCustomRig")));
	ERR_FAIL_COND(custom_rig_builder == nullptr || build_custom_rig_button == nullptr);
	custom_rig_instructions = custom_rig_builder->get_node<Label>(NodePath("Instructions"));
	custom_rig_parent_label = custom_rig_builder->get_node<Label>(NodePath("ActiveParent"));
	custom_rig_bone_list = custom_rig_builder->get_node<VBoxContainer>(NodePath("BoneScroll/BoneList"));
	custom_rig_finish_button = custom_rig_builder->get_node<Button>(NodePath("Actions/Finish"));
	custom_rig_cancel_button = custom_rig_builder->get_node<Button>(NodePath("Actions/Cancel"));
	build_custom_rig_button->connect("pressed", callable_mp(this, &CharacterEditor::on_build_custom_rig_pressed));
	custom_rig_finish_button->connect("pressed", callable_mp(this, &CharacterEditor::on_finish_custom_rig_pressed));
	custom_rig_cancel_button->connect("pressed", callable_mp(this, &CharacterEditor::on_cancel_custom_rig_pressed));
}

// The character is being switched: its skeleton is freed anyway, only our own state is dropped.
void CharacterEditor::custom_rig_on_character_loaded() {
	if (custom_rig_active) {
		custom_bones.clear();
		exit_custom_rig_mode();
	}
}

void CharacterEditor::on_build_custom_rig_pressed() {
	if (body.is_null()) {
		return;
	}
	custom_rig_active = true;
	custom_bones.clear();
	custom_active_parent = StringName();
	custom_next_number = 1;
	// (collected once per session: per click it cost tens of seconds on a dense mesh)
	cached_mesh_triangles = Array();
	MeshPenetrationGeometry::collect_mesh_triangles(body->get_node3d(), cached_mesh_triangles, AABB(), false);
	rig_external_actions->hide();
	custom_rig_builder->show();
	rebuild_custom_bone_list();
	update_custom_parent_label();
	update_finish_button();
	status_label->set_text("Click the character's mesh to place bones");
}

void CharacterEditor::place_custom_bone(const Vector3 &p_point) {
	if (!custom_rig_active || body.is_null()) {
		return;
	}
	Skeleton3D *bones = skeleton();
	const Vector3 origin = bones->get_global_transform().affine_inverse().xform(p_point);
	const String name = next_custom_bone_name();
	const String parent = custom_active_parent;
	Dictionary entry;
	entry["name"] = name;
	entry["parent"] = parent;
	entry["origin"] = origin;
	custom_bones.push_back(entry);
	const int bone = bones->get_bone_count();
	bones->add_bone(name);
	if (!parent.is_empty()) {
		bones->set_bone_parent(bone, bones->find_bone(parent));
		bones->set_bone_rest(bone, Transform3D(Basis(), origin - (Vector3)find_custom_bone(parent)["origin"]));
	} else {
		bones->set_bone_rest(bone, Transform3D(Basis(), origin));
	}
	custom_active_parent = name;
	selected_bone = name;
	rebuild_custom_bone_list();
	update_custom_parent_label();
	update_finish_button();
	rebuild_bone_gizmo();
}

// A click while building: on an existing bone it becomes the next bone's parent (branching skeletons); on the mesh it places a bone there.
void CharacterEditor::custom_rig_click(const Vector2 &p_position) {
	const StringName bone = bone_at_screen_position(p_position);
	if (bone != StringName()) {
		if (custom_rig_active) {
			custom_active_parent = bone;
			update_custom_parent_label();
			select_custom_bone(bone);
		}
		return;
	}
	if (cached_mesh_triangles.is_empty()) {
		return;
	}
	const Variant hit = MeshPenetrationGeometry::raycast_mesh_surface(cached_mesh_triangles, camera->project_ray_origin(p_position), camera->project_ray_normal(p_position), camera->get_far());
	if (hit.get_type() != Variant::NIL) {
		place_custom_bone(hit);
	}
}

void CharacterEditor::on_custom_bone_set_parent(const String &p_bone) {
	custom_active_parent = p_bone;
	update_custom_parent_label();
	select_custom_bone(p_bone);
}

void CharacterEditor::on_custom_bone_renamed(const String &p_new_name, const String &p_old_name) {
	const String name = p_new_name.strip_edges();
	if (name.is_empty() || name == p_old_name) {
		rebuild_custom_bone_list();
		return;
	}
	if (!find_custom_bone(name).is_empty()) {
		status_label->set_text(vformat("A bone named %s already exists", name));
		rebuild_custom_bone_list();
		return;
	}
	const String old = p_old_name; // (a copy: the rows that hold it are about to be rebuilt)
	for (Dictionary &entry : custom_bones) {
		if (String(entry["name"]) == old) {
			entry["name"] = name;
		} else if (String(entry["parent"]) == old) {
			entry["parent"] = name;
		}
	}
	if (String(custom_active_parent) == old) {
		custom_active_parent = name;
		update_custom_parent_label();
	}
	if (String(selected_bone) == old) {
		selected_bone = name;
	}
	rebuild_custom_rig_skeleton();
	// (every row's buttons hold the name it was made with)
	rebuild_custom_bone_list();
}

void CharacterEditor::on_custom_bone_position_changed(double p_value, const String &p_bone, int p_axis) {
	Dictionary entry = find_custom_bone(p_bone);
	if (entry.is_empty()) {
		return;
	}
	Vector3 origin = entry["origin"];
	origin[p_axis] = (real_t)p_value;
	entry["origin"] = origin;
	rebuild_custom_rig_skeleton();
}

// Only leaves can be deleted: a v1 correction tool, not an undo system.
void CharacterEditor::on_custom_bone_delete(const String &p_bone) {
	const String name = p_bone; // (a copy: the row that holds it is freed below)
	if (custom_bone_has_children(name)) {
		status_label->set_text(vformat("Can't delete %s - it has child bones. Delete those first.", name));
		return;
	}
	int index = -1;
	for (size_t i = 0; i < custom_bones.size(); i++) {
		if (String(custom_bones[i]["name"]) == name) {
			index = (int)i;
			break;
		}
	}
	if (index < 0) {
		return;
	}
	custom_bones.erase(custom_bones.begin() + index);
	if (String(custom_active_parent) == name) {
		custom_active_parent = StringName();
	}
	rebuild_custom_rig_skeleton();
	rebuild_custom_bone_list();
	update_custom_parent_label();
	update_finish_button();
}

void CharacterEditor::update_finish_button() {
	custom_rig_finish_button->set_disabled(custom_bones.empty());
}

bool CharacterEditor::custom_bone_has_children(const String &p_bone) const {
	for (const Dictionary &entry : custom_bones) {
		if (String(entry["parent"]) == p_bone) {
			return true;
		}
	}
	return false;
}

Dictionary CharacterEditor::find_custom_bone(const String &p_bone) const {
	for (const Dictionary &entry : custom_bones) {
		if (String(entry["name"]) == p_bone) {
			return entry;
		}
	}
	return Dictionary();
}

String CharacterEditor::next_custom_bone_name() {
	String name;
	do {
		name = vformat("Bone%d", custom_next_number);
		custom_next_number++;
	} while (!find_custom_bone(name).is_empty());
	return name;
}

// The gizmo is a child of the skeleton: it moves to the new one before the old one is freed.
void CharacterEditor::replace_skeleton(Skeleton3D *p_new) {
	Skeleton3D *old = skeleton();
	if (Node3D *root = bone_debug_root) {
		old->remove_child(root);
		p_new->add_child(root);
	}
	memdelete(old);
	body->set_skeleton(p_new);
	rebuild_bone_gizmo();
}

void CharacterEditor::rebuild_custom_rig_skeleton() {
	if (body.is_null()) {
		return;
	}
	Skeleton3D *fresh = memnew(Skeleton3D);
	fresh->set_name("Skeleton3D");
	skeleton()->get_parent()->add_child(fresh);
	for (const Dictionary &entry : custom_bones) {
		const int bone = fresh->get_bone_count();
		fresh->add_bone(entry["name"]);
		const String parent = entry["parent"];
		Vector3 origin = entry["origin"];
		if (!parent.is_empty()) {
			fresh->set_bone_parent(bone, fresh->find_bone(parent));
			origin -= (Vector3)find_custom_bone(parent)["origin"];
		}
		fresh->set_bone_rest(bone, Transform3D(Basis(), origin));
	}
	replace_skeleton(fresh);
}

void CharacterEditor::rebuild_custom_bone_list() {
	free_rows(custom_rig_bone_list);
	for (const Dictionary &entry : custom_bones) {
		add_custom_bone_row(entry);
	}
}

void CharacterEditor::add_custom_bone_row(const Dictionary &p_entry) {
	const String name = p_entry["name"];
	const Vector3 origin = p_entry["origin"];
	PanelContainer *row_panel = memnew(PanelContainer);
	row_panel->set_meta("bone_name", name);
	custom_rig_bone_list->add_child(row_panel);
	style_custom_bone_row(row_panel, name == String(selected_bone));
	MarginContainer *margin = memnew(MarginContainer);
	for (const char *side : { "margin_left", "margin_right", "margin_top", "margin_bottom" }) {
		margin->add_theme_constant_override(side, 4);
	}
	row_panel->add_child(margin);
	VBoxContainer *row = memnew(VBoxContainer);
	row->add_theme_constant_override("separation", 4);
	margin->add_child(row);
	HBoxContainer *header = memnew(HBoxContainer);
	header->add_theme_constant_override("separation", 6);
	row->add_child(header);
	LineEdit *name_field = memnew(LineEdit);
	name_field->set_text(name);
	name_field->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	name_field->connect("text_submitted", callable_mp(this, &CharacterEditor::on_custom_bone_renamed).bind(name));
	name_field->connect("focus_entered", callable_mp(this, &CharacterEditor::select_custom_bone).bind(name));
	header->add_child(name_field);
	const bool active_parent = String(custom_active_parent) == name;
	Button *set_parent = memnew(Button);
	set_parent->set_text(active_parent ? String::utf8("Parent ✓") : String("Set Parent"));
	set_parent->set_disabled(active_parent);
	set_parent->set_custom_minimum_size(Vector2(90, 0));
	set_parent->connect("pressed", callable_mp(this, &CharacterEditor::on_custom_bone_set_parent).bind(name));
	header->add_child(set_parent);
	Button *remove = memnew(Button);
	remove->set_text("Delete");
	remove->set_disabled(custom_bone_has_children(name));
	remove->set_custom_minimum_size(Vector2(70, 0));
	remove->connect("pressed", callable_mp(this, &CharacterEditor::on_custom_bone_delete).bind(name));
	header->add_child(remove);
	for (int axis = 0; axis < 3; axis++) {
		HBoxContainer *axis_row = memnew(HBoxContainer);
		axis_row->add_theme_constant_override("separation", 6);
		row->add_child(axis_row);
		Label *axis_label = memnew(Label);
		axis_label->set_custom_minimum_size(Vector2(20, 0));
		axis_label->set_text(AXES[axis]);
		axis_label->add_theme_color_override("font_color", AXIS_COLORS[axis]);
		axis_row->add_child(axis_label);
		HSlider *slider = memnew(HSlider);
		slider->set_min(-2.0);
		slider->set_max(2.0);
		slider->set_step(0.001);
		slider->set_value(origin[axis]);
		slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		slider->connect("value_changed", callable_mp(this, &CharacterEditor::on_custom_bone_position_changed).bind(name, axis));
		axis_row->add_child(slider);
	}
}

// Selecting a bone here reuses the Pose tab's highlight; only the list's row needs its own.
void CharacterEditor::select_custom_bone(const String &p_bone) {
	selected_bone = p_bone;
	update_bone_gizmo();
	for (int i = 0; i < custom_rig_bone_list->get_child_count(); i++) {
		if (PanelContainer *row = Object::cast_to<PanelContainer>(custom_rig_bone_list->get_child(i))) {
			style_custom_bone_row(row, String(row->get_meta("bone_name", "")) == String(selected_bone));
		}
	}
}

void CharacterEditor::style_custom_bone_row(PanelContainer *p_row, bool p_selected) {
	if (!p_selected) {
		p_row->remove_theme_stylebox_override("panel");
		return;
	}
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(Color(1.0, 0.72, 0.12, 0.12));
	style->set_border_color(Color(1.0, 0.72, 0.12, 1.0));
	style->set_border_width_all(1);
	style->set_corner_radius_all(4);
	p_row->add_theme_stylebox_override("panel", style);
}

void CharacterEditor::update_custom_parent_label() {
	custom_rig_parent_label->set_text(custom_active_parent == StringName() ? String("Parent: none (next bone becomes a root)") : vformat("Parent: %s", custom_active_parent));
}

void CharacterEditor::on_cancel_custom_rig_pressed() {
	custom_bones.clear();
	exit_custom_rig_mode();
	if (body.is_null()) {
		return;
	}
	Skeleton3D *fresh = memnew(Skeleton3D);
	fresh->set_name("Skeleton3D");
	skeleton()->get_parent()->add_child(fresh);
	replace_skeleton(fresh);
}

void CharacterEditor::exit_custom_rig_mode() {
	custom_rig_active = false;
	custom_active_parent = StringName();
	cached_mesh_triangles = Array();
	custom_rig_builder->hide();
	rig_external_actions->show();
	free_rows(custom_rig_bone_list);
}

// Weights the mesh against the placed bones and saves it, with the same records as a generated humanoid rig.
void CharacterEditor::finish_custom_rig(const Callable &p_done) {
	auto stop = [&p_done]() {
		if (p_done.is_valid()) {
			p_done.call();
		}
	};
	if (custom_bones.empty()) {
		status_label->set_text("Place at least one bone first");
		stop();
		return;
	}
	const String kind = resolved_custom_kind();
	const Dictionary info = custom_characters.get(kind, Dictionary());
	if (info.is_empty()) {
		stop();
		return;
	}
	const String source = info.get("source_model_path", info.get("model_path", ""));
	if (source.is_empty()) {
		rig_summary->set_text("The imported character has no source model path");
		stop();
		return;
	}
	const String output = CharacterCatalog::generated_output_path(CharacterCatalog::ensure_id(info), source);
	custom_rig_finish_button->set_disabled(true);
	status_label->set_text("Weighting mesh to the custom skeleton...");
	after_frames(1, callable_mp(this, &CharacterEditor::weight_custom_rig).bind(kind, info, source, output, p_done));
}

void CharacterEditor::weight_custom_rig(const String &p_kind, const Dictionary &p_info, const String &p_source, const String &p_output, const Callable &p_done) {
	const Dictionary result = CharacterEditorAutorigger::generate_from_skeleton(skeleton(), p_source, p_output);
	custom_rig_finish_button->set_disabled(false);
	if (!(bool)result.get("ok", false)) {
		status_label->set_text(vformat(String::utf8("Could not save custom rig · %s"), result.get("error", "unknown error")));
	} else {
		Dictionary info = p_info;
		info["source_model_path"] = p_source;
		info["kind_id"] = p_kind;
		info["model_path"] = result["path"];
		info["bone_prefix"] = Variant();
		info["has_skin"] = true;
		info["humanoid_map"] = result["humanoid_map"];
		info["generated_rig"] = true;
		info["joint_positions"] = result["joint_positions"];
		info["default_joint_positions"] = Dictionary(result["joint_positions"]).duplicate(true);
		custom_characters[p_kind] = info;
		save_profile(result["path"], result["humanoid_map"]);
		save_generated_character(info);
		custom_bones.clear();
		exit_custom_rig_mode();
		load_character(character_kind);
		show_bones_toggle->set_pressed_no_signal(true);
		on_show_bones_toggled(true);
		set_stage(STAGE_RIG, false);
		status_label->set_text(vformat(String::utf8("Saved custom rig · %d bones"), (int64_t)result["bone_count"]));
	}
	if (p_done.is_valid()) {
		p_done.call();
	}
}
