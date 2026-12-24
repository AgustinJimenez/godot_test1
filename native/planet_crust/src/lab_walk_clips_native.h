#pragma once

// Repairs of the source clips of the procedural walk lab (lab_walk_native.h), made on the clip once it is fitted to its skeleton; and the two-bone leg they share with the walk.

#include "lab_script.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

namespace godot {

// Turns a bone for its child to point at a place (all in the skeleton).
void walk_aim(Skeleton3D *p_skeleton, int p_bone, const Vector3 &p_child, const Vector3 &p_target);

// Two bones from p_from to p_to, bent towards p_pole; their lengths, and how far short of straight they stay.
struct WalkTwoBones {
	Vector3 middle, end;
	template <typename Pole>
	WalkTwoBones(const Vector3 &p_from, const Vector3 &p_to, double p_upper, double p_lower, double p_margin, Pole p_pole) {
		const Vector3 way = p_to - p_from, direction = way.normalized();
		const double distance = CLAMP((double)way.length(), Math::abs(p_upper - p_lower) + 0.001, p_upper + p_lower - p_margin);
		const double along = (p_upper * p_upper - p_lower * p_lower + distance * distance) / (2.0 * distance), out = Math::sqrt(MAX(0.0, p_upper * p_upper - along * along));
		Vector3 pole = p_pole(direction);
		if (pole.length_squared() < 0.000001) {
			pole = Vector3(1, 0, 0) - direction * direction.x;
		}
		end = p_from + direction * distance;
		middle = p_from + direction * along + pole.normalized() * out;
	}
};

// The UAL sprint opens its knee 67 degrees from one key to the next (30 a second): the legs' turns as a running mean over p_spread seconds (the sigma of a Gaussian).
void walk_smooth_legs(const Ref<Animation> &p_clip, const Skeleton3D *p_skeleton, double p_spread);

// "Descending Stairs" was exported with its feet held over a flat floor: the hips go down two treads and the feet none, so it ends in a squat. Gives the feet their treads back, and closes the loop.
void walk_restore_descent(const Ref<Animation> &p_clip, Skeleton3D *p_skeleton);

void walk_in_place(const Ref<Animation> &p_clip); // takes the travel from the first key to the last out of every position

} // namespace godot
