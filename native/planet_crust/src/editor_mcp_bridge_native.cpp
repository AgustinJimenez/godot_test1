// The MCP editor bridge: an agent and the person at the editor see the same thing.
#include "editor_plugins_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/editor_debugger_session.hpp>
#include <godot_cpp/classes/editor_file_system.hpp>
#include <godot_cpp/classes/editor_interface.hpp>
#include <godot_cpp/classes/editor_selection.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

const int DEFAULT_PORT = 8791;
const char *HOST = "127.0.0.1";

Dictionary ok(const Variant &p_result) {
	Dictionary out;
	out["ok"] = true;
	out["result"] = p_result;
	return out;
}

Dictionary fail(const String &p_error) {
	Dictionary out;
	out["ok"] = false;
	out["error"] = p_error;
	return out;
}

// runtime command -> debugger message, its arguments from the request, the timeout
struct Forward {
	const char *cmd;
	const char *message;
	const char *arguments; // "name:type:default;..." type s (string), f (float), i (int), b (bool)
	double timeout;
};

const Forward FORWARDS[] = {
	{ "set_live_view", "mcp:set_view", "mode:s:", 5.0 },
	{ "select_live_bone", "mcp:select_bone", "name:s:", 5.0 },
	{ "set_live_camera_angle", "mcp:set_camera_angle", "angle:s:", 5.0 },
	{ "load_live_pose", "mcp:load_pose", "path:s:", 5.0 },
	{ "save_live_pose", "mcp:save_pose", "path:s:", 5.0 },
	{ "set_live_animation", "mcp:set_animation", "name:s:", 5.0 },
	{ "set_live_hand_openness", "mcp:set_hand_openness", "value:f:0", 5.0 },
	{ "pick_live_bone", "mcp:pick_bone", "screen_x:f:0;screen_y:f:0", 5.0 },
	{ "get_live_object_state", "mcp:get_object_state", "", 5.0 },
	{ "check_live_penetration", "mcp:check_penetration", "", 25.0 },
	{ "set_live_mesh_visible", "mcp:set_mesh_visible", "visible:b:1", 5.0 },
	{ "set_live_show_bones", "mcp:set_show_bones", "enabled:b:1", 5.0 },
	{ "set_live_character", "mcp:set_character", "kind:s:player", 15.0 },
	{ "test_import_character", "mcp:test_import_character", "source_path:s:", 60.0 },
	{ "test_button_click", "mcp:test_button_click", "node_path:s:", 10.0 },
	{ "test_popup_item_click", "mcp:test_popup_item_click", "node_path:s:;item_id:i:0", 10.0 },
	{ "test_retarget_parity", "mcp:test_retarget_parity", "source_glb_path:s:;source_clip:s:;gameplay_clip:s:;manifest_path:s:", 30.0 },
	{ "get_live_character_bounds", "mcp:get_character_bounds", "", 5.0 },
	{ "get_live_bone_screen_positions", "mcp:get_bone_screen_positions", "", 5.0 },
	// (generous: the click tests every triangle of the character's mesh)
	{ "click_live_custom_rig", "mcp:click_custom_rig", "screen_x:f:0;screen_y:f:0", 30.0 },
	{ "custom_rig_action", "mcp:custom_rig_action", "action:s:;bone:s:;extra:s:", 30.0 },
};

Array forward_arguments(const Forward &p_forward, const Dictionary &p_request) {
	Array out;
	const PackedStringArray parts = String(p_forward.arguments).split(";", false);
	for (int64_t i = 0; i < parts.size(); i++) {
		const PackedStringArray spec = parts[i].split(":");
		const Variant given = p_request.get(spec[0], Variant());
		const bool missing = !p_request.has(spec[0]);
		if (spec[1] == "s") {
			out.append(missing ? spec[2] : String(given));
		} else if (spec[1] == "f") {
			out.append(missing ? spec[2].to_float() : (double)given);
		} else if (spec[1] == "i") {
			out.append(missing ? spec[2].to_int() : (int64_t)(double)given);
		} else {
			out.append(missing ? spec[2] == "1" : (bool)given);
		}
	}
	return out;
}

} // namespace

bool McpBridgeDebugger::_capture(const String &p_message, const Array &p_data, int32_t p_session) {
	if (on_message.is_valid()) {
		on_message.call(p_message, p_data);
	}
	return true;
}

bool McpBridgeDebugger::send_to_runtime(const String &p_message, const Array &p_data) {
	bool sent = false;
	const Array sessions = get_sessions();
	for (int64_t i = 0; i < sessions.size(); i++) {
		const Ref<EditorDebuggerSession> session = sessions[i];
		if (session.is_valid() && session->is_active()) {
			session->send_message(p_message, p_data);
			sent = true;
		}
	}
	return sent;
}

void McpBridgePlugin::_enter_tree() {
	set_process(false);
	OS *os = OS::get_singleton();
	// the bridge is for an agent sharing the visible editor: headless import and CI runs neither need it nor should take its port
	if (DisplayServer::get_singleton()->get_name() == "headless" && !os->has_environment("MCP_BRIDGE_HEADLESS")) {
		return;
	}
	const int port = os->has_environment("MCP_BRIDGE_PORT") ? (int)os->get_environment("MCP_BRIDGE_PORT").to_int() : DEFAULT_PORT;
	server.instantiate();
	const Error error = server->listen(port, HOST);
	if (error != OK) {
		UtilityFunctions::push_error(vformat("MCP bridge: failed to listen on %s:%d (%s)", HOST, port, UtilityFunctions::error_string(error)));
		server.unref();
		return;
	}
	register_debugger();
	set_process(true);
	UtilityFunctions::print(vformat("MCP bridge: listening on %s:%d", HOST, port));
}

void McpBridgePlugin::_exit_tree() {
	set_process(false);
	waiting.clear();
	if (peer.is_valid()) {
		peer->disconnect_from_host();
		peer.unref();
	}
	if (server.is_valid()) {
		server->stop();
		server.unref();
	}
	unregister_debugger();
}

void McpBridgePlugin::register_debugger() {
	debugger.instantiate();
	debugger->set_listener(callable_mp(this, &McpBridgePlugin::on_runtime_message));
	add_debugger_plugin(debugger);
}

void McpBridgePlugin::unregister_debugger() {
	if (debugger.is_valid()) {
		remove_debugger_plugin(debugger);
		debugger.unref();
	}
}

void McpBridgePlugin::_process(double p_delta) {
	if (importing) {
		finish_import();
	}
	const uint64_t now = Time::get_singleton()->get_ticks_msec();
	for (size_t i = 0; i < waiting.size();) {
		if (now >= waiting[i].deadline) {
			respond(waiting[i].peer, fail(waiting[i].message == "mcp:pose_dump" ? "Timed out waiting for a pose dump from the running scene" : "Timed out waiting for confirmation from the running scene"));
			waiting.erase(waiting.begin() + i);
		} else {
			i++;
		}
	}
	if (server.is_null()) {
		return;
	}
	if (peer.is_null() && server->is_connection_available()) {
		peer = server->take_connection();
		received.clear();
	}
	if (peer.is_null()) {
		return;
	}
	peer->poll();
	if (peer->get_status() != StreamPeerTCP::STATUS_CONNECTED) {
		peer.unref();
		return;
	}
	const int available = peer->get_available_bytes();
	if (available <= 0) {
		return;
	}
	const Array chunk = peer->get_partial_data(available);
	if ((int)chunk[0] != OK) {
		return;
	}
	received.append_array(chunk[1]);
	const int64_t newline = received.find(10);
	if (newline < 0) {
		return;
	}
	const String line = received.slice(0, newline).get_string_from_utf8();
	received = received.slice(newline + 1);
	// the connection is handed on: a request that waits for the played scene must not block the next one
	const Ref<StreamPeerTCP> handed = peer;
	peer.unref();
	handle_line(line, handed);
}

void McpBridgePlugin::handle_line(const String &p_line, const Ref<StreamPeerTCP> &p_peer) {
	const Variant parsed = JSON::parse_string(p_line);
	if (parsed.get_type() != Variant::DICTIONARY) {
		respond(p_peer, fail("Request must be a JSON object"));
		return;
	}
	Dictionary reply;
	if (handle(parsed, p_peer, reply)) {
		respond(p_peer, reply);
	}
}

void McpBridgePlugin::respond(const Ref<StreamPeerTCP> &p_peer, const Dictionary &p_reply) {
	Ref<StreamPeerTCP> to = p_peer;
	to->put_data((JSON::stringify(p_reply) + String("\n")).to_utf8_buffer());
	to->disconnect_from_host();
}

bool McpBridgePlugin::forward(const String &p_message, const Array &p_data, const Ref<StreamPeerTCP> &p_peer, double p_timeout, Dictionary &r_reply, const String &p_answer) {
	if (debugger.is_null()) {
		r_reply = fail("Pose debugger plugin not initialized");
		return true;
	}
	if (!EditorInterface::get_singleton()->is_playing_scene()) {
		r_reply = fail("No scene is currently playing - call play_scene first");
		return true;
	}
	if (!debugger->send_to_runtime(p_message, p_data)) {
		r_reply = fail("No active debugger session to query");
		return true;
	}
	waiting.push_back({ p_peer, p_answer, Time::get_singleton()->get_ticks_msec() + (uint64_t)(p_timeout * 1000.0) });
	return false;
}

bool McpBridgePlugin::handle(const Dictionary &p_request, const Ref<StreamPeerTCP> &p_peer, Dictionary &r_reply) {
	const String cmd = p_request.get("cmd", "");
	EditorInterface *editor = EditorInterface::get_singleton();
	if (cmd == "reload_bridge") {
		unregister_debugger();
		register_debugger();
		r_reply = ok("Reloaded the debugger plugin (the bridge itself is native: restart the editor after rebuilding it)");
		return true;
	}
	// An embedded game only draws while the "Game" tab is shown: a wait for a drawn frame would hang otherwise
	if (editor->is_playing_scene()) {
		editor->set_main_screen_editor("Game");
	}
	auto playing_error = [this, editor]() {
		if (debugger.is_null()) {
			return String("Pose debugger plugin not initialized");
		}
		return editor->is_playing_scene() ? String() : String("No scene is currently playing - call play_scene first");
	};
	Node *root = editor->get_edited_scene_root();
	if (cmd == "rescan_filesystem") {
		editor->get_resource_filesystem()->scan();
		r_reply = ok("Filesystem rescan triggered");
	} else if (cmd == "open_scene") {
		const String path = p_request.get("path", "");
		if (path.is_empty()) {
			r_reply = fail("Missing 'path'");
		} else if (!ResourceLoader::get_singleton()->exists(path)) {
			r_reply = fail(vformat("No resource at %s", path));
		} else {
			editor->open_scene_from_path(path);
			editor->set_main_screen_editor("3D");
			r_reply = ok(vformat("Opened %s", path));
		}
	} else if (cmd == "select_node") {
		const String path = p_request.get("node_path", "");
		if (path.is_empty()) {
			r_reply = fail("Missing 'node_path'");
		} else if (root == nullptr) {
			r_reply = fail("No scene is currently open in the editor");
		} else if (Node *node = root->get_node_or_null(NodePath(path))) {
			EditorSelection *selection = editor->get_selection();
			selection->clear();
			selection->add_node(node);
			r_reply = ok(vformat("Selected %s", String(node->get_path())));
		} else {
			r_reply = fail(vformat("No node at %s in the current edited scene", path));
		}
	} else if (cmd == "get_state") {
		Array selected;
		const TypedArray<Node> nodes = editor->get_selection()->get_selected_nodes();
		for (int64_t i = 0; i < nodes.size(); i++) {
			selected.append(String(Object::cast_to<Node>((Object *)nodes[i])->get_path()));
		}
		Dictionary state;
		state["current_scene"] = root != nullptr ? Variant(root->get_scene_file_path()) : Variant();
		state["edited_scene_root"] = root != nullptr ? Variant(root->get_name()) : Variant();
		state["selected_nodes"] = selected;
		state["is_playing_scene"] = editor->is_playing_scene();
		r_reply = ok(state);
	} else if (cmd == "play_scene") {
		if (root == nullptr) {
			r_reply = fail("No scene is currently open in the editor");
		} else {
			editor->play_current_scene();
			r_reply = ok(vformat("Playing %s", root->get_scene_file_path()));
		}
	} else if (cmd == "stop_scene") {
		editor->stop_playing_scene();
		r_reply = ok("Stopped");
	} else if (cmd == "dump_live_pose") {
		return forward("mcp:request_pose_dump", Array::make(String(p_request.get("name_filter", ""))), p_peer, 5.0, r_reply, "mcp:pose_dump");
	} else if (cmd == "set_bone_rotation") {
		const String error = playing_error();
		const String bone = p_request.get("bone", "");
		if (!error.is_empty()) {
			r_reply = fail(error);
		} else if (bone.is_empty()) {
			r_reply = fail("Missing 'bone'");
		} else {
			return forward("mcp:set_bone_rotation", Array::make(bone, (double)p_request.get("x", 0.0), (double)p_request.get("y", 0.0), (double)p_request.get("z", 0.0)), p_peer, 5.0, r_reply);
		}
	} else if (cmd == "set_object") {
		Dictionary payload;
		for (const char *key : { "attachment_index", "position", "rotation", "scale" }) {
			payload[key] = p_request.get(key, Variant());
		}
		return forward("mcp:set_object_transform", Array::make(JSON::stringify(payload)), p_peer, 5.0, r_reply);
	} else if (cmd == "capture_live_pose") {
		const String error = playing_error();
		const String path = p_request.get("path", "");
		if (!error.is_empty()) {
			r_reply = fail(error);
		} else if (path.is_empty()) {
			r_reply = fail("Missing 'path'");
		} else {
			return forward("mcp:capture_screenshot", Array::make(path, (bool)p_request.get("include_ui", false)), p_peer, 8.0, r_reply);
		}
	} else {
		for (const Forward &entry : FORWARDS) {
			if (cmd == entry.cmd) {
				return forward(entry.message, forward_arguments(entry, p_request), p_peer, entry.timeout, r_reply);
			}
		}
		r_reply = fail(vformat("Unknown cmd: %s", cmd));
	}
	return true;
}

void McpBridgePlugin::on_runtime_message(const String &p_message, const Array &p_data) {
	// the played character editor's Import buttons: only this process can run the importer, so it asks
	if (p_message == "mcp:import_asset_request") {
		import_asset(p_data.size() > 0 ? String(p_data[0]) : String(), p_data.size() > 1 ? String(p_data[1]) : String());
		return;
	}
	for (size_t i = 0; i < waiting.size();) {
		if (waiting[i].message != p_message) {
			i++;
			continue;
		}
		const String payload = p_data.size() > 0 ? String(p_data[0]) : String("{}");
		const Variant parsed = JSON::parse_string(payload);
		const bool is_dictionary = parsed.get_type() == Variant::DICTIONARY;
		if (p_message == "mcp:pose_dump") {
			respond(waiting[i].peer, ok(is_dictionary ? parsed : Variant(Dictionary())));
		} else {
			respond(waiting[i].peer, is_dictionary ? Dictionary(parsed) : fail("Malformed command_result payload"));
		}
		waiting.erase(waiting.begin() + i);
	}
}

// Copies the file into the project and has the editor import it. A new folder is unknown to EditorFileSystem until scan_sources() (a background scan) finds it;
// reimport_files() fails before that.
void McpBridgePlugin::import_asset(const String &p_source, const String &p_destination) {
	Dictionary result;
	if (p_source.is_empty() || p_destination.is_empty()) {
		result = fail("Missing source or destination path");
	} else if (!FileAccess::file_exists(p_source)) {
		result = fail(vformat("Source file not found: %s", p_source));
	} else {
		const String absolute = ProjectSettings::get_singleton()->globalize_path(p_destination);
		DirAccess::make_dir_recursive_absolute(absolute.get_base_dir());
		const Error error = DirAccess::copy_absolute(p_source, absolute);
		if (error == OK) {
			EditorInterface::get_singleton()->get_resource_filesystem()->scan_sources();
			importing = true;
			import_path = p_destination;
			return;
		}
		result = fail(vformat("Copy failed: %s", UtilityFunctions::error_string(error)));
	}
	debugger->send_to_runtime("mcp:import_asset_result", Array::make(JSON::stringify(result)));
}

void McpBridgePlugin::finish_import() {
	EditorFileSystem *files = EditorInterface::get_singleton()->get_resource_filesystem();
	if (files->is_scanning()) {
		return;
	}
	importing = false;
	files->update_file(import_path);
	files->reimport_files(PackedStringArray({ import_path }));
	Dictionary result;
	result["ok"] = true;
	result["path"] = import_path;
	if (debugger.is_valid()) {
		debugger->send_to_runtime("mcp:import_asset_result", Array::make(JSON::stringify(result)));
	}
}
