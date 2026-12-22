#pragma once

// The one-shot command line tools that were `--script` GDScripts: each is a node whose scene runs it,
//   godot --headless --path . res://tools/<tool>.tscn -- <arguments>
// and GripAreaEditor, the tool scene that places an item's grip area in the editor.

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

// Runs run() once the tree is up and quits with its result. Nothing happens when the tool's scene is opened in the editor.
class CommandTool : public Node {
	GDCLASS(CommandTool, Node)

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void run_and_quit();
	virtual int run() { return 0; }
};

// Writes the enemy definitions (systems/enemies/defs/*.tres) so they can be tuned in the editor. --out=DIR/ writes them elsewhere.
class ToolMakeEnemyDefs : public CommandTool {
	GDCLASS(ToolMakeEnemyDefs, CommandTool)

protected:
	static void _bind_methods() {}

public:
	int run() override;
};

// Writes the weapons' stats (items/stats/*.tres). --out=DIR/ writes them elsewhere.
class ToolMakeWeaponStats : public CommandTool {
	GDCLASS(ToolMakeWeaponStats, CommandTool)

protected:
	static void _bind_methods() {}

public:
	int run() override;
};

// Builds an atlas of Poly Haven (CC0) maps: 1024 px slots in 3 columns x 2 rows, the photo's colour in rgb and its height in alpha. By default the bark atlas.
//   -- <folder with the downloads> [--out=res://assets/textures/rock/rock_atlas.png --slots=name1,name2,...]
// (each slot name has <name>_diff.jpg and <name>_disp.png in the folder). Then write the .import (AGENTS.md "Surface relief from photographs").
class ToolBuildBarkAtlas : public CommandTool {
	GDCLASS(ToolBuildBarkAtlas, CommandTool)

protected:
	static void _bind_methods() {}

public:
	int run() override;
};

// Retargets one clip from a source FBX/GLB skeleton onto a character's skeleton (HumanoidRetargeter) and saves it as a .res Animation.
//   -- source=res://clip.fbx [source_anim=<name, default the first>] target_manifest=res://X.character.json | target_model=res://model.fbx
//      output=res://out.res [force_loop=true] [additive=true: a clip authored as a delta from the rest pose]
class ToolRetargetCli : public CommandTool {
	GDCLASS(ToolRetargetCli, CommandTool)

protected:
	static void _bind_methods() {}

public:
	int run() override;
};

// The JSON files of tools/uasset_anim/uasset_anim.py -> one scene each: a Skeleton3D (the Unreal mannequin's, in Godot's axes) and an AnimationPlayer with the clip.
//   -- --in=DIR_OF_JSON --out=res://assets/animations/unreal
class ToolBuildUassetScenes : public CommandTool {
	GDCLASS(ToolBuildUassetScenes, CommandTool)

protected:
	static void _bind_methods() {}

public:
	int run() override;
};

// Places an item's grip area in the editor: open res://tools/grip_area_editor.tscn, set `item` in the inspector, and the item's model appears with its grip area as
// the `GripArea` shape. Move, turn and resize it with the editor's handles (sphere, capsule or box; the long axis, local Y, is the handle the fingers close round;
// local Z points along the fingers) and press "Save grip area to item" to write it into the item's .tres.
class GripAreaEditor : public Node3D {
	GDCLASS(GripAreaEditor, Node3D)

	Ref<Resource> item;
	uint64_t model_id = 0;

	Node *area_node();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void load_item();
	void save();
	void set_item(const Ref<Resource> &p_item);
	Ref<Resource> get_item() const { return item; }
	Callable get_save_button() const;
	Callable get_reload_button() const;
};

} // namespace godot
