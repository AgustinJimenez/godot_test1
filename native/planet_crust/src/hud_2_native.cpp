#include "hud_native_internal.h"

namespace {
const double FREE_SPEED_MIN = 2.0;
const double FREE_SPEED_MAX = 18000.0;

// item kinds in the order the object list shows them, with their headings
const int ITEM_GROUP_ORDER[5] = { Item::WEAPON, Item::CONSUMABLE, Item::AMMO, Item::KEY, Item::MISC };
String group_name(int p_kind) {
	switch (p_kind) {
		case Item::WEAPON:
			return "WEAPONS";
		case Item::CONSUMABLE:
			return "CONSUMABLES";
		case Item::AMMO:
			return "AMMUNITION";
		case Item::KEY:
			return "KEY ITEMS";
		default:
			return "MISCELLANEOUS";
	}
}

} // namespace

void Hud::_show_anim_page() {
	_hide_pages(anim_panel_anchor);
	anim_panel_anchor->show();
}

void Hud::_show_object_page() {
	_build_object_list();
	_hide_pages(object_panel);
	object_panel->show();
	_refresh_object_list();
}

void Hud::_show_character_page() {
	_build_character_list();
	_hide_pages(character_panel);
	character_panel->show();
	_refresh_character_list();
}

void Hud::_build_object_list() {
	if (_object_list_built) {
		return;
	}
	_object_list_built = true;
	Ref<Resource> catalog = ResourceLoader::get_singleton()->load("res://items/gameplay_items.tres");
	if (catalog.is_null()) {
		return;
	}
	const Array all_items = catalog->get("items");
	for (int kind : ITEM_GROUP_ORDER) {
		std::vector<Ref<Item>> group_items;
		for (int i = 0; i < all_items.size(); i++) {
			Ref<Item> item = all_items[i];
			if (item.is_valid() && item->kind == kind) {
				group_items.push_back(item);
			}
		}
		if (group_items.empty()) {
			continue;
		}
		Label *header = memnew(Label);
		header->set_text(group_name(kind));
		header->add_theme_color_override("font_color", Color(0.6f, 0.7f, 1, 1));
		header->add_theme_font_size_override("font_size", 14);
		object_list->add_child(header);
		for (const Ref<Item> &item : group_items) {
			_add_object_row(item);
		}
	}
}

void Hud::_add_object_row(const Ref<Item> &p_item) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_theme_constant_override("separation", 8);
	object_list->add_child(row);

	Label *name_label = memnew(Label);
	name_label->set_text(p_item->display_name);
	name_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	row->add_child(name_label);

	Label *count_label = memnew(Label);
	count_label->set_custom_minimum_size(Vector2(72, 0));
	count_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	row->add_child(count_label);

	Button *add_button = memnew(Button);
	add_button->set_custom_minimum_size(Vector2(72, 0));
	add_button->set_text("Add");
	add_button->connect("pressed", Callable(this, "_on_debug_add_item").bind(p_item));
	row->add_child(add_button);

	Button *equip_button = nullptr;
	if (p_item->kind == Item::WEAPON) {
		equip_button = memnew(Button);
		equip_button->set_custom_minimum_size(Vector2(84, 0));
		equip_button->set_text("Equip");
		equip_button->connect("pressed", Callable(this, "_on_debug_equip_item").bind(p_item));
		row->add_child(equip_button);
	}

	Dictionary entry;
	entry["item"] = p_item;
	entry["count_label"] = count_label;
	entry["add_button"] = add_button;
	entry["equip_button"] = equip_button != nullptr ? Variant(equip_button) : Variant();
	_object_rows.push_back(entry);
}

void Hud::_refresh_object_list() {
	if (!_object_list_built || _inventory == nullptr) {
		return;
	}
	Node *player = _player();
	for (int i = 0; i < _object_rows.size(); i++) {
		const Dictionary row = _object_rows[i];
		Ref<Item> item = row["item"];
		const int count = _inventory->count_of(item);
		Label *count_label = Object::cast_to<Label>(row["count_label"]);
		Button *add_button = Object::cast_to<Button>(row["add_button"]);
		count_label->set_text(vformat("Owned: %d", count));
		const bool owned = item->max_stack == 1 && count > 0;
		add_button->set_disabled(owned);
		add_button->set_text(owned ? "Owned" : "Add");
		Button *equip_button = Object::cast_to<Button>(row["equip_button"]);
		if (equip_button == nullptr) {
			continue;
		}
		const bool equipped = player != nullptr && (bool)player->call("is_item_equipped", item);
		equip_button->set_text(equipped ? "Equipped" : "Equip");
		equip_button->set_disabled(equipped);
	}
}

// Lists whatever CharacterCatalog.list_all() finds on disk - the same catalog the character editor tool builds / persists.
// Built lazily, once.
void Hud::_build_character_list() {
	if (_character_list_built) {
		return;
	}
	_character_list_built = true;
	Dictionary catalog = CharacterCatalog::list_all();
	Array kind_ids = catalog.keys();
	std::vector<String> ids;
	for (int i = 0; i < kind_ids.size(); i++) {
		ids.push_back(kind_ids[i]);
	}
	auto display = [&](const String &p_id) {
		const Dictionary info = catalog[p_id];
		return String(info.get("display_name", p_id));
	};
	std::sort(ids.begin(), ids.end(), [&](const String &a, const String &b) { return display(a) < display(b); });
	for (const String &id : ids) {
		_add_character_row(catalog[id]);
	}
	if (ids.empty()) {
		Label *empty_label = memnew(Label);
		empty_label->set_text("No catalog characters yet - import one in the character editor tool.");
		empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD);
		character_list->add_child(empty_label);
	}
}

void Hud::_add_character_row(const Dictionary &p_info) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_theme_constant_override("separation", 8);
	character_list->add_child(row);

	Label *name_label = memnew(Label);
	name_label->set_text(String(p_info.get("display_name", p_info.get("kind_id", "?"))));
	name_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	row->add_child(name_label);

	Button *select_button = memnew(Button);
	select_button->set_custom_minimum_size(Vector2(84, 0));
	select_button->set_text("Select");
	select_button->connect("pressed", Callable(this, "_on_character_button_pressed").bind(p_info));
	row->add_child(select_button);

	Dictionary entry;
	entry["info"] = p_info;
	entry["select_button"] = select_button;
	_character_rows.push_back(entry);
}

void Hud::_refresh_character_list() {
	for (int i = 0; i < _character_rows.size(); i++) {
		const Dictionary row = _character_rows[i];
		Object::cast_to<Button>(row["select_button"])->set_disabled(_character_swap_in_progress);
	}
}

// Rebaking a full retargeted clip library onto an arbitrary skeleton isn't instant: shows a status message and disables the list
// for two frames before doing the actual swap (see _process), so the message paints before the hitch.
void Hud::_on_character_button_pressed(const Dictionary &p_info) {
	if (_character_swap_in_progress) {
		return;
	}
	Node *player = _player();
	if (player == nullptr || player->get("body").operator Object *() == nullptr) {
		return;
	}
	const String model_path = p_info.get("model_path", "");
	if (!ResourceLoader::get_singleton()->exists(model_path)) {
		toast(vformat("Character asset missing: %s", model_path));
		return;
	}
	const String display_name = p_info.get("display_name", model_path.get_file());
	_character_swap_in_progress = true;
	_swap_info = p_info.duplicate();
	_swap_info["display_name"] = display_name;
	character_status_label->set_text(vformat("Loading %s...", display_name));
	character_status_label->show();
	_refresh_character_list();
	_swap_frames_left = 2;
}

void Hud::_on_debug_add_item(const Ref<Item> &p_item) {
	if (_inventory == nullptr) {
		return;
	}
	if (_inventory->add_item(p_item, 1) == 0) {
		toast("Added " + p_item->display_name);
	} else {
		toast("Inventory full");
	}
	_refresh_object_list();
}

void Hud::_on_debug_equip_item(const Ref<Item> &p_item) {
	if (_inventory == nullptr) {
		return;
	}
	if (_inventory->count_of(p_item) == 0 && _inventory->add_item(p_item, 1) != 0) {
		toast("Inventory full");
		return;
	}
	Node *player = _player();
	if (player == nullptr || !player->has_method("toggle_equip_item")) {
		return;
	}
	if (!(bool)player->call("is_item_equipped", p_item)) {
		player->call("toggle_equip_item", p_item);
	}
	toast("Equipped " + p_item->display_name);
	_refresh_inventory();
}

// Lazily builds one section (label + buttons) per group returned by PlayerBody.get_animation_groups(), so this can't drift out of sync
// with whatever clips actually exist.
void Hud::_build_anim_list(Node *p_player) {
	if (_anim_list_built || p_player == nullptr) {
		return;
	}
	Object *body_obj = p_player->get("body");
	PlayerBody *body = Object::cast_to<PlayerBody>(body_obj);
	if (body == nullptr) {
		return;
	}
	_anim_list_built = true;
	const Dictionary groups = body->get_animation_groups();
	const Array group_names = groups.keys();
	for (int g = 0; g < group_names.size(); g++) {
		Label *header = memnew(Label);
		header->set_text(String(group_names[g]).to_upper());
		header->add_theme_color_override("font_color", Color(0.6f, 0.7f, 1, 1));
		header->add_theme_font_size_override("font_size", 13);
		anim_list->add_child(header);
		const Array clips = groups[group_names[g]];
		for (int c = 0; c < clips.size(); c++) {
			const StringName anim_name = clips[c];
			Button *button = memnew(Button);
			button->set_text(anim_name == StringName("unarmed_idle") ? String("Default") : String(anim_name));
			button->connect("pressed", Callable(this, "_on_anim_button_pressed").bind(anim_name));
			anim_list->add_child(button);
		}
	}
}

void Hud::_on_anim_button_pressed(const StringName &p_anim_name) {
	Node *player = _player();
	PlayerBody *body = player != nullptr ? Object::cast_to<PlayerBody>(player->get("body").operator Object *()) : nullptr;
	if (body != nullptr) {
		body->call("play_debug_anim", p_anim_name);
	}
}

void Hud::_on_fov_gizmo_button_pressed() {
	Node *player = _player();
	if (player == nullptr || !player->has_method("toggle_fov_gizmo")) {
		return;
	}
	player->call("toggle_fov_gizmo");
	fov_gizmo_button->set_text((bool)player->get("show_fov_gizmo") ? "FOV Gizmo: ON" : "FOV Gizmo: OFF");
}

void Hud::_on_perf_detail_toggled(bool p_enabled) {
	_perf_detail = p_enabled;
	_gpu_passes.clear();
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs->has_method("set_frame_profiling_enabled")) {
		rs->call("set_frame_profiling_enabled", p_enabled); // (the renderer stamps each pass; costs a little: only while shown)
	}
	const RID viewport_rid = get_viewport()->get_viewport_rid();
	rs->viewport_set_measure_render_time(viewport_rid, p_enabled); // (the GPU time costs a little: only while shown)
	_perf_cpu_last = -1.0;
	if (p_enabled) { // (the lines are wide: the label spans the top right corner and its text ends at the edge)
		fps_label->set_anchor(SIDE_LEFT, 1.0f);
		fps_label->set_anchor(SIDE_RIGHT, 1.0f);
		fps_label->set_offset(SIDE_LEFT, -420.0f);
		fps_label->set_offset(SIDE_RIGHT, -14.0f);
		fps_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	}
	if (p_enabled && !fps_label->is_visible()) {
		show_fps_toggle->set_pressed(true);
	}
	_fps_refresh_left = 0.0;
}

// FPS, frame time, GPU time, the render thread's CPU time, draw calls, triangles, VRAM, RAM and the process's CPU load (all cores = 100 %).
String Hud::_perf_text() {
	RenderingServer *rs = RenderingServer::get_singleton();
	const RID viewport_rid = get_viewport()->get_viewport_rid();
	const double fps = Engine::get_singleton()->get_frames_per_second();
	const double gpu = rs->viewport_get_measured_render_time_gpu(viewport_rid);
	const double render_cpu = rs->viewport_get_measured_render_time_cpu(viewport_rid);
	const RenderingServer::ViewportRenderInfoType visible = RenderingServer::VIEWPORT_RENDER_INFO_TYPE_VISIBLE;
	const int calls = rs->viewport_get_render_info(viewport_rid, visible, RenderingServer::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME);
	const int prims = rs->viewport_get_render_info(viewport_rid, visible, RenderingServer::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME);
	const double video = (double)Performance::get_singleton()->get_monitor(Performance::RENDER_VIDEO_MEM_USED) / 1048576.0;
	const double ram = PerfProbe::memory_mb();
	String load_text = "n/a";
	const double cpu_now = PerfProbe::cpu_seconds();
	const double now = (double)Time::get_singleton()->get_ticks_msec() / 1000.0;
	if (cpu_now >= 0.0 && _perf_cpu_last >= 0.0 && now > _perf_time_last) {
		load_text = vformat("%d %%", roundi(100.0 * (cpu_now - _perf_cpu_last) / ((now - _perf_time_last) * std::fmax((double)PerfProbe::cores(), 1.0))));
	}
	_perf_cpu_last = cpu_now;
	_perf_time_last = now;
	String text = vformat("%d FPS  (%.1f ms)\nGPU %.1f ms | render CPU %.1f ms\nCPU load %s (%d cores)\nDraw calls %d | %.1f M triangles\nVRAM %d MB | RAM %d MB",
			roundi(fps), 1000.0 / std::fmax(fps, 1.0), gpu, render_cpu, load_text, OS::get_singleton()->get_processor_count(), calls, (double)prims / 1.0e6, roundi(video), roundi(ram));
	return text + _pass_text() + probe_text;
}

// Reads the renderer's per-pass timestamps once a frame: each area's time is the gap to the next stamp (names that start with < or > only mark a span).
void Hud::_sample_gpu_passes() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs->has_method("get_frame_profile_areas")) {
		return;
	}
	const int64_t frame = rs->call("get_frame_profile_frame");
	if (frame == _gpu_frame_seen) {
		return;
	}
	_gpu_frame_seen = frame;
	const Array areas = rs->call("get_frame_profile_areas");
	Dictionary now;
	for (int index = 0; index < areas.size() - 1; index++) {
		const Dictionary area = areas[index];
		const Dictionary next = areas[index + 1];
		const String name = area["name"];
		if (name.begins_with("<") || name.begins_with(">")) {
			continue;
		}
		now[name] = (double)now.get(name, 0.0) + (double)next["gpu_msec"] - (double)area["gpu_msec"];
	}
	const Array old_keys = _gpu_passes.keys();
	for (int i = 0; i < old_keys.size(); i++) {
		if (!now.has(old_keys[i])) {
			now[old_keys[i]] = 0.0;
		}
	}
	const Array keys = now.keys();
	for (int i = 0; i < keys.size(); i++) {
		const double target = now[keys[i]];
		const double current = _gpu_passes.get(keys[i], target);
		_gpu_passes[keys[i]] = Math::lerp(current, target, 0.05); // (a running average: steady numbers)
	}
}

// The passes by cost, each with its share of the GPU time and a bar: where a frame goes.
String Hud::_pass_text() {
	if (_gpu_passes.is_empty()) {
		return "";
	}
	std::vector<String> names;
	double total = 0.0;
	const Array keys = _gpu_passes.keys();
	for (int i = 0; i < keys.size(); i++) {
		names.push_back(keys[i]);
		total += (double)_gpu_passes[keys[i]];
	}
	std::sort(names.begin(), names.end(), [&](const String &a, const String &b) { return (double)_gpu_passes[a] > (double)_gpu_passes[b]; });
	String text = vformat("\n-- GPU by pass (%.1f ms) --", total);
	const int shown = std::min((int)names.size(), 10);
	for (int index = 0; index < shown; index++) {
		const double ms = _gpu_passes[names[index]];
		const double share = ms / std::fmax(total, 0.001);
		text += vformat("\n%s %4.1f ms %3d %%  %s", names[index].left(22).rpad(22), ms, roundi(share * 100.0), String("█").repeat(roundi(share * 14.0)));
	}
	return text;
}

void Hud::_on_show_fps_toggled(bool p_enabled) {
	show_fps_debug = p_enabled;
	fps_label->set_visible(p_enabled);
	_fps_refresh_left = 0.0;
}

// Toggles any full-screen post-process overlay in the "visual_filters" group.
void Hud::_on_visual_filters_toggled(bool p_enabled) {
	const TypedArray<Node> overlays = get_tree()->get_nodes_in_group("visual_filters");
	for (int i = 0; i < overlays.size(); i++) {
		if (CanvasItem *overlay = Object::cast_to<CanvasItem>(overlays[i])) {
			overlay->set_visible(p_enabled);
		}
	}
}

void Hud::_on_free_mode_toggled(bool p_enabled) {
	Node *player = _player();
	if (player != nullptr && player->has_method("set_free_mode")) {
		player->call("set_free_mode", p_enabled);
	}
}

// Free mode speed: the slider is the exponent, so the whole range from a stroll to crossing a planet is on one short slider.
void Hud::_on_free_speed_changed(double p_value) {
	const double speed = FREE_SPEED_MIN * std::pow(FREE_SPEED_MAX / FREE_SPEED_MIN, p_value);
	if (speed < 100.0) {
		free_speed_value_label->set_text(vformat("%d m/s", roundi(speed)));
	} else {
		free_speed_value_label->set_text(vformat("%d km/h", roundi(speed * 3.6)));
	}
	Node *player = _player();
	if (player != nullptr) {
		player->set("free_mode_speed", speed);
	}
}

void Hud::_on_detached_camera_toggled(bool p_enabled) {
	Node *player = _player();
	if (player != nullptr && player->has_method("set_detached_camera_active")) {
		player->call("set_detached_camera_active", p_enabled);
	}
}

void Hud::_on_foot_ik_follow_toggled(bool p_enabled) {
	Node *controller = get_tree()->get_first_node_in_group("foot_ik_camera_preset");
	if (controller == nullptr) {
		foot_ik_follow_toggle->set_pressed_no_signal(false);
		return;
	}
	controller->call("set_stair_foot_follow_enabled", p_enabled);
	foot_ik_follow_toggle->set_pressed_no_signal((bool)controller->call("is_stair_foot_follow_enabled"));
}

void Hud::_on_foot_ik_joint_graph_toggled(bool p_enabled) {
	Node *graph = get_tree()->get_first_node_in_group("foot_ik_joint_history_graph");
	if (graph == nullptr) {
		foot_ik_joint_graph_toggle->set_pressed_no_signal(false);
		return;
	}
	graph->call("set_graph_visible", p_enabled);
}

void Hud::_on_foot_ik_record_toggled(bool p_enabled) {
	FootIkRecorder *recorder = Object::cast_to<FootIkRecorder>(get_tree()->get_first_node_in_group("foot_ik_recorder"));
	if (recorder != nullptr) {
		recorder->set_recording(p_enabled);
	}
}

void Hud::_on_foot_ik_residual_mode_toggled(bool p_enabled) {
	Node *controller = get_tree()->get_first_node_in_group("foot_ik_camera_preset");
	if (controller == nullptr) {
		foot_ik_residual_mode_toggle->set_pressed_no_signal(false);
		return;
	}
	controller->call("set_residual_stair_mode", p_enabled);
}

void Hud::_on_foot_ik_phase_locked_mode_toggled(bool p_enabled) {
	Node *controller = get_tree()->get_first_node_in_group("foot_ik_camera_preset");
	if (controller == nullptr) {
		foot_ik_phase_locked_mode_toggle->set_pressed_no_signal(false);
		return;
	}
	controller->call("set_phase_locked_mode", p_enabled);
}

void Hud::_on_skeleton_visible_toggled(bool p_enabled) {
	Node *player = _player();
	PlayerBody *body = player != nullptr ? Object::cast_to<PlayerBody>(player->get("body").operator Object *()) : nullptr;
	if (body != nullptr) {
		body->set_skeleton_visible(p_enabled);
	}
}

// Engine.time_scale, not get_tree().paused: a global engine setting that takes effect as soon as the debug menu closes and the tree resumes.
void Hud::_on_slow_mo_value_changed(double p_value) {
	Engine::get_singleton()->set_time_scale(p_value);
	slow_mo_value_label->set_text(vformat("%d%%", roundi(p_value * 100.0)));
}

void Hud::_on_debug_apply() {
	const double x = debug_field_x->get_text().to_float();
	const double y = debug_field_y->get_text().to_float();
	const double z = debug_field_z->get_text().to_float();
	Node *player = _player();
	if (player != nullptr) {
		player->call("set_eye_offset", Vector3((real_t)x, (real_t)y, (real_t)z));
	}
	toast(vformat("EYE_OFFSET = (%.3f, %.3f, %.3f)", x, y, z));
}

void Hud::_on_slot_pressed(int p_index) {
	_selected = p_index;
	_refresh_inventory();
}

void Hud::_on_use_pressed() {
	if (_selected < 0 || Dictionary(_inventory->slots[_selected]).is_empty()) {
		return;
	}
	Ref<Item> item = Dictionary(_inventory->slots[_selected])["item"];
	if (item->kind == Item::WEAPON) {
		Node *player = _player();
		if (player == nullptr || !player->has_method("toggle_equip_item")) {
			return;
		}
		const bool equipped = (bool)player->call("toggle_equip_item", item);
		toast(String(equipped ? "Equipped " : "Unequipped ") + item->display_name);
	} else if (item->kind == Item::CONSUMABLE && item->heal_amount > 0 && _health != nullptr) {
		const double restored = _health->heal((double)item->heal_amount);
		if (restored <= 0.0) {
			toast("Health is already full");
		} else {
			_inventory->remove_at(_selected, 1);
			toast(vformat("Used %s (+%d HP)", item->display_name, (int)restored));
		}
	} else if (item->kind == Item::CONSUMABLE) {
		_inventory->remove_at(_selected, 1);
		toast("Used " + item->display_name);
	} else {
		toast("No use for that right now");
	}
	_refresh_inventory();
}

void Hud::_on_drop_pressed() {
	if (_selected < 0 || Dictionary(_inventory->slots[_selected]).is_empty()) {
		return;
	}
	Ref<Item> item = Dictionary(_inventory->slots[_selected])["item"];
	_inventory->remove_at(_selected, 1);
	Node3D *player = Object::cast_to<Node3D>(_inventory->get_parent());
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://levels/props/item_pickup.tscn");
	ItemPickup *pickup = scene.is_valid() ? Object::cast_to<ItemPickup>(scene->instantiate()) : nullptr;
	if (pickup != nullptr && player != nullptr) {
		pickup->item = item;
		pickup->count = 1;
		get_tree()->get_current_scene()->add_child(pickup);
		const Vector3 forward = -player->get_global_transform().basis.get_column(2);
		pickup->set_global_position(player->get_global_position() + forward * 0.9f + Vector3(0, 0.05f, 0));
	}
	toast("Dropped " + item->display_name);
	_refresh_inventory();
}
