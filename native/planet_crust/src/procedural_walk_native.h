#pragma once

// A walking cycle made from a small gait profile (AGENT_TASKS/110). `extract` measures one stride of a reference walk (a retargeted Animation
// on a rig) and keeps only periodic curves: the pelvis, each foot's path and roll, the knee's bend direction, the twist of thigh and shin, and
// the global turn of the spine, head, arms and toes, each as a few Fourier harmonics, plus the contact timing and the rig's measurements
// scaled by leg length. `generate` builds a looping Animation from that profile alone (the reference clip is not needed): the pelvis and the
// feet are evaluated from the phase, each leg is solved from the target rig's own segment lengths, and the rest of the body is posed from the
// rig's rest pose and the curves. Cadence and the distance between the feet are parameters of `generate`.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class ProceduralWalkNative : public RefCounted {
	GDCLASS(ProceduralWalkNative, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary extract(const Ref<Animation> &p_reference, Skeleton3D *p_rig, const Dictionary &p_map, const Dictionary &p_options);
	static Ref<Animation> generate(const Dictionary &p_profile, Skeleton3D *p_rig, const Dictionary &p_map, const Dictionary &p_params);
	// A profile for `generate` made from numbers alone (no reference clip): a crouched idle with a staggered stance, the torso leaning forward, the arms held ready, breathing, a slow weight shift and a slow look about.
	static Dictionary crouch_profile(Skeleton3D *p_rig, const Dictionary &p_map, const Dictionary &p_params);
};

} // namespace godot
