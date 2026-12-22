#pragma once

// The project's editor plugins: the GPU cloth gizmos (were addons/godot_gpu_cloth/plugin.gd and its gizmo scripts) and the MCP bridge (was addons/mcp_bridge).
// They load with the extension; there is no plugin.cfg to toggle.

#include "gpu_cloth_native.h"

#include <godot_cpp/classes/editor_debugger_plugin.hpp>
#include <godot_cpp/classes/editor_node3d_gizmo.hpp>
#include <godot_cpp/classes/editor_node3d_gizmo_plugin.hpp>
#include <godot_cpp/classes/editor_plugin.hpp>
#include <godot_cpp/classes/stream_peer_tcp.hpp>
#include <godot_cpp/classes/tcp_server.hpp>

#include <vector>

namespace godot {

// The gizmo lines, apart from the editor so they can be checked without it.
class GpuClothGizmoLines : public RefCounted {
	GDCLASS(GpuClothGizmoLines, RefCounted)

protected:
	static void _bind_methods();

public:
	static PackedVector3Array collider(GPUClothCollider *p_node);
	// material name -> line points: the particles coloured by cloth weight, and the pin lines
	static Dictionary solver(GPUClothSolver *p_solver);
};

class GpuClothColliderGizmo : public EditorNode3DGizmoPlugin {
	GDCLASS(GpuClothColliderGizmo, EditorNode3DGizmoPlugin)

protected:
	static void _bind_methods() {}

public:
	GpuClothColliderGizmo();
	String _get_gizmo_name() const override { return "GPUClothCollider"; }
	bool _has_gizmo(Node3D *p_node) const override;
	void _redraw(const Ref<EditorNode3DGizmo> &p_gizmo) override;
};

class GpuClothSolverGizmo : public EditorNode3DGizmoPlugin {
	GDCLASS(GpuClothSolverGizmo, EditorNode3DGizmoPlugin)

protected:
	static void _bind_methods() {}

public:
	GpuClothSolverGizmo();
	String _get_gizmo_name() const override { return "GPUClothSolver"; }
	bool _has_gizmo(Node3D *p_node) const override;
	void _redraw(const Ref<EditorNode3DGizmo> &p_gizmo) override;
};

class GpuClothEditorPlugin : public EditorPlugin {
	GDCLASS(GpuClothEditorPlugin, EditorPlugin)

	Ref<GpuClothColliderGizmo> collider_gizmo;
	Ref<GpuClothSolverGizmo> solver_gizmo;

protected:
	static void _bind_methods() {}

public:
	void _enter_tree() override;
	void _exit_tree() override;
};

// Captures the "mcp:*" debugger messages of the played scene and sends it commands.
class McpBridgeDebugger : public EditorDebuggerPlugin {
	GDCLASS(McpBridgeDebugger, EditorDebuggerPlugin)

	Callable on_message;

protected:
	static void _bind_methods() {}

public:
	void set_listener(const Callable &p_listener) { on_message = p_listener; }
	bool _has_capture(const String &p_capture) const override { return p_capture == "mcp"; }
	bool _capture(const String &p_message, const Array &p_data, int32_t p_session) override;
	bool send_to_runtime(const String &p_message, const Array &p_data);
};

// Lets tools/character_editor_mcp drive the open editor over a local TCP socket: one newline-ended JSON request and reply per connection.
// MCP_BRIDGE_PORT changes the port (8791); MCP_BRIDGE_HEADLESS=1 listens in a headless editor too (checks).
class McpBridgePlugin : public EditorPlugin {
	GDCLASS(McpBridgePlugin, EditorPlugin)

	struct Waiting {
		Ref<StreamPeerTCP> peer;
		String message; // the runtime message that answers the request
		uint64_t deadline = 0;
	};

	Ref<TCPServer> server;
	Ref<StreamPeerTCP> peer;
	PackedByteArray received;
	Ref<McpBridgeDebugger> debugger;
	std::vector<Waiting> waiting;
	// an asset the played scene asked to have imported
	bool importing = false;
	String import_path;

	void register_debugger();
	void unregister_debugger();
	void handle_line(const String &p_line, const Ref<StreamPeerTCP> &p_peer);
	// Returns the reply, or nothing (false) after queueing a wait for the played scene.
	bool handle(const Dictionary &p_request, const Ref<StreamPeerTCP> &p_peer, Dictionary &r_reply);
	bool forward(const String &p_message, const Array &p_data, const Ref<StreamPeerTCP> &p_peer, double p_timeout, Dictionary &r_reply, const String &p_answer = "mcp:command_result");
	static void respond(const Ref<StreamPeerTCP> &p_peer, const Dictionary &p_reply);
	void on_runtime_message(const String &p_message, const Array &p_data);
	void import_asset(const String &p_source, const String &p_destination);
	void finish_import();

protected:
	static void _bind_methods() {}

public:
	void _enter_tree() override;
	void _exit_tree() override;
	void _process(double p_delta) override;
};

} // namespace godot
