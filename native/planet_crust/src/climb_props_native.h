#pragma once

// Climbable props made of code: a brick wall of holds, a ladder and a rope (formerly GDScript nodes).

#include <godot_cpp/classes/node3d.hpp>

namespace godot {

class ClimbHoldWall : public Node3D {
	GDCLASS(ClimbHoldWall, Node3D)

	int columns = 9;
	int rows = 9;
	Vector2 spacing = Vector2(0.45, 0.4);
	Vector3 hold_size = Vector3(0.14, 0.08, 0.1);
	double depth = 0.05;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	int get_columns() const { return columns; }
	void set_columns(int p_value) { columns = p_value; }
	int get_rows() const { return rows; }
	void set_rows(int p_value) { rows = p_value; }
	Vector2 get_spacing() const { return spacing; }
	void set_spacing(const Vector2 &p_value) { spacing = p_value; }
	Vector3 get_hold_size() const { return hold_size; }
	void set_hold_size(const Vector3 &p_value) { hold_size = p_value; }
	double get_depth() const { return depth; }
	void set_depth(double p_value) { depth = p_value; }
};

class ClimbLadder : public Node3D {
	GDCLASS(ClimbLadder, Node3D)

	double height = 5.0;
	double width = 0.5;
	double rung_spacing = 0.3;
	double depth = 0.12;
	double first_rung = 0.3;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	double get_height() const { return height; }
	void set_height(double p_value) { height = p_value; }
	double get_width() const { return width; }
	void set_width(double p_value) { width = p_value; }
	double get_rung_spacing() const { return rung_spacing; }
	void set_rung_spacing(double p_value) { rung_spacing = p_value; }
	double get_depth() const { return depth; }
	void set_depth(double p_value) { depth = p_value; }
	double get_first_rung() const { return first_rung; }
	void set_first_rung(double p_value) { first_rung = p_value; }
};

class ClimbRope : public Node3D {
	GDCLASS(ClimbRope, Node3D)

	double length = 6.0;
	double radius = 0.03;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	double get_length() const { return length; }
	void set_length(double p_value) { length = p_value; }
	double get_radius() const { return radius; }
	void set_radius(double p_value) { radius = p_value; }
};

} // namespace godot
