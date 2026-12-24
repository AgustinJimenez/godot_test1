#pragma once

// The panels of the clip viewer (lab_clip_viewer_native.h): the sliders of an idle's or a walk's variation, the gaits made by ProceduralWalkNative, and the joint tweaks kept per clip.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/check_box.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <functional>
#include <map>
#include <vector>

namespace godot {

// A line of a panel: a caption, a slider and its value in words.
struct ClipSliderRow {
	HSlider *slider = nullptr;
	Label *value = nullptr;
};
ClipSliderRow clip_slider_row(Node *p_rows, const String &p_caption, double p_low, double p_high, double p_step, int p_caption_width, int p_value_width);

class ClipVariationPanel : public PanelContainer {
	GDCLASS(ClipVariationPanel, PanelContainer)

public:
	struct Control {
		const char *key;
		const char *caption;
		double low, high, step, start;
		const char *format;
	};

private:
	std::vector<Control> controls;
	std::map<String, ClipSliderRow> rows;

	void change(double p_value, const String &p_key, bool p_notify);
	void reset();

protected:
	static void _bind_methods() {}

public:
	Dictionary values; // key -> value: the layers read the same dictionary
	Button *glance_button = nullptr;
	std::function<void(const String &)> edited; // the key of the slider, or "reset"
	std::function<void()> glance_requested;

	void build(const Ref<StyleBoxFlat> &p_style, bool p_walking);
	double value(const char *p_key) const { return values[p_key]; }
};

// One gait of ProceduralWalkNative: a profile (fitted once to a retargeted clip, or made from numbers) and the looping clip generated from it, again at every edit.
struct ClipGait {
	const char *kind; // "gait" (fitted to the reference) or "crouch_idle" (numbers alone: the reference is only the clip to compare it with)
	const char *style;
	const char *reference;
	const char *name;
	const char *hands;
	const char *title;
	double cadence_low, cadence_high; // steps a minute
	double width_low, width_high; // m between the ankles
	double arms, tuck, lean; // degrees: the arms off the torso, the forearms in toward the middle, the torso forward
	double traits[6]; // how much of the fitted motion to keep (1: as fitted), in the order of TRAITS
	double width_shift, cadence_scale; // the gait's own stance and cadence against the fitted ones
};

class ClipGaitPanel : public PanelContainer {
	GDCLASS(ClipGaitPanel, PanelContainer)

	const ClipGait *gait = nullptr;
	Skeleton3D *skeleton = nullptr;
	Dictionary roles;
	AnimationPlayer *player = nullptr;
	Ref<AnimationLibrary> library;
	std::function<void(const String &)> load_clip; // makes the viewer retarget a clip into the library
	CheckBox *compare_box = nullptr;
	CheckBox *switch_box = nullptr;
	ClipSliderRow cadence_row, width_row, arms_row, tuck_row, lean_row, trait_rows[6];
	Label *readout = nullptr;
	double cadence = 0.0; // steps a minute, 0: the profile's
	double step_width = 0.0;
	bool own_width = false; // step_width was set with the slider (else it is the profile's)
	double arms = 0.0, tuck = 0.0, lean = 0.0;
	double traits[6] = {};

	void show_values();
	void show_profile();
	void reset();
	void edited(bool p_always = false);
	double clip_length(bool p_made) const;
	double period() const;
	double own_step_width() const;
	double figure(const char *p_key, double p_default = 0.0) const { return profile.get(p_key, p_default); }

protected:
	static void _bind_methods() {}

public:
	static const std::vector<ClipGait> &gaits();
	static const char *const TRAITS[6];

	Dictionary profile;
	String failure;
	bool comparing = false; // the walk's variation is off, to compare the two clips
	bool showing_made = false; // the generated clip is the one on screen
	std::function<void()> rebuilt;

	void setup(Skeleton3D *p_skeleton, const Dictionary &p_roles, AnimationPlayer *p_player, const Ref<AnimationLibrary> &p_library, const Ref<StyleBoxFlat> &p_style, const ClipGait &p_gait, const std::function<void(const String &)> &p_load_clip);
	String reference() const { return gait->reference; }
	String clip_name() const { return gait->name; }
	bool prepare(); // fits the profile the first time
	Ref<Animation> generated(const Dictionary &p_params = Dictionary());
	bool rebuild(); // a fresh clip in the library
	double phase_of(double p_time, bool p_made) const; // the stride's phase (0: the left heel strikes)
	double time_of(double p_phase, bool p_made) const;
	void sync_switches(bool p_made, bool p_comparing);
	void update_readout(double p_time, bool p_made);
};

// Joint tweaks of the clip on screen: a joint lifted, turned out and twisted by some degrees on every frame. The angles are the body's, so a number means the same on both sides: Lift takes
// the limb's end forward (+), Out away from the body (+), Twist turns about the bone; for the spine, neck and head: lean forward, lean left, turn left.
// Kept per clip in assets/animation/gvhmr_pack/tweaks.json, and applied to the library's clip from an untouched copy each time, so edits never pile up.
class ClipTweaksPanel : public PanelContainer {
	GDCLASS(ClipTweaksPanel, PanelContainer)

	struct Untouched {
		Ref<Animation> clip; // the library's, as last tweaked
		Ref<Animation> copy;
	};
	struct Axes {
		Vector3 left, up, forward;
	};
	Skeleton3D *skeleton = nullptr;
	Dictionary roles;
	AnimationPlayer *player = nullptr;
	Ref<AnimationLibrary> library;
	String clip;
	Dictionary tweaks; // clip -> role -> [lift, out, twist] in degrees
	std::map<String, Untouched> untouched;
	OptionButton *joint = nullptr;
	OptionButton *side = nullptr;
	ClipSliderRow rows[3];
	Label *summary = nullptr;

	PackedStringArray chosen_roles() const;
	void show_joint();
	void edit();
	void reset_joint();
	void reset_clip();
	void save() const;
	Axes body_axes() const;
	void apply_role(const Ref<Animation> &p_clip, const String &p_role, const Array &p_degrees, const Axes &p_axes);
	void pose_at(const Ref<Animation> &p_clip, double p_time);

protected:
	static void _bind_methods() {}

public:
	std::function<void()> changed;
	std::function<void(bool, double)> variation_changed;

	void setup(Skeleton3D *p_skeleton, const Dictionary &p_roles, AnimationPlayer *p_player, const Ref<AnimationLibrary> &p_library, const Ref<StyleBoxFlat> &p_style);
	void set_clip(const String &p_name);
	void apply(const String &p_name); // (stop the player first)
};

} // namespace godot
