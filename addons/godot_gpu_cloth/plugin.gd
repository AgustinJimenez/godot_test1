@tool
extends EditorPlugin
## Adds the editor gizmos of GPUClothSolver and GPUClothCollider (native classes of planet_crust).

const ColliderGizmoPlugin = preload("src/gpu_cloth_collider_gizmo.gd")
const SolverGizmoPlugin = preload("src/gpu_cloth_solver_gizmo.gd")

var _collider_gizmo: EditorNode3DGizmoPlugin
var _solver_gizmo: EditorNode3DGizmoPlugin


func _enter_tree() -> void:
	_collider_gizmo = ColliderGizmoPlugin.new()
	add_node_3d_gizmo_plugin(_collider_gizmo)
	_solver_gizmo = SolverGizmoPlugin.new()
	add_node_3d_gizmo_plugin(_solver_gizmo)


func _exit_tree() -> void:
	remove_node_3d_gizmo_plugin(_collider_gizmo)
	remove_node_3d_gizmo_plugin(_solver_gizmo)
