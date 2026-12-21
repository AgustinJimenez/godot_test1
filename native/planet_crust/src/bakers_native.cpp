#include "bakers_native.h"

#include "flora_meshes_native.h"
#include "planet_tile_native.h"

#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/texture_layered.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace godot;

namespace {

using KV = std::pair<Variant, Variant>;

Dictionary D(std::initializer_list<KV> p_list) {
	Dictionary d;
	for (const KV &entry : p_list) {
		d[entry.first] = entry.second;
	}
	return d;
}

Array A(std::initializer_list<Variant> p_list) {
	Array a;
	for (const Variant &entry : p_list) {
		a.push_back(entry);
	}
	return a;
}

PackedFloat32Array PF(std::initializer_list<float> p_list) {
	PackedFloat32Array a;
	a.resize((int64_t)p_list.size());
	int64_t i = 0;
	for (float v : p_list) {
		a.set(i++, v);
	}
	return a;
}

#include "bake_fit_data.inc"

Ref<Shader> shader_at(const char *p_name) {
	return ResourceLoader::get_singleton()->load(String("res://shaders/world/") + p_name);
}

PackedVector3Array colours_of(const Array &p_colours) {
	PackedVector3Array out;
	for (int64_t i = 0; i < p_colours.size(); i++) {
		const Color c = p_colours[i];
		out.push_back(Vector3(c.r, c.g, c.b));
	}
	return out;
}

Vector3 vec3_of(const Color &p_c) {
	return Vector3(p_c.r, p_c.g, p_c.b);
}

double lookup(const std::map<std::string, double> &p_map, const String &p_name, double p_default) {
	auto found = p_map.find(std::string(p_name.utf8().get_data()));
	return found == p_map.end() ? p_default : found->second;
}

bool has_env(const char *p_name) {
	return OS::get_singleton()->has_environment(p_name);
}

bool is_headless() {
	return DisplayServer::get_singleton()->get_name() == "headless";
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// BakeJob / BakeTicket

void BakeJob::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_tick"), &BakeJob::_tick);
}

void BakeJob::_tick() {
	if (--waits > 0) {
		return;
	}
	RenderingServer *server = RenderingServer::get_singleton();
	if (server->is_connected("frame_post_draw", Callable(this, "_tick"))) {
		server->disconnect("frame_post_draw", Callable(this, "_tick"));
	}
	Ref<Image> image;
	if (viewport != nullptr) {
		SubViewport *vp = Object::cast_to<SubViewport>(viewport);
		image = vp->get_texture()->get_image();
		vp->queue_free();
	}
	ImageDone callback = done;
	queue_free();
	callback(image);
}

void BakeJob::render(Node *p_host, const Ref<Shader> &p_shader, const Dictionary &p_params, int p_width, int p_height, bool p_transparent, ImageDone p_done) {
	SubViewport *vp = memnew(SubViewport);
	vp->set_size(Vector2i(p_width, p_height));
	vp->set_disable_3d(true);
	vp->set_transparent_background(p_transparent);
	vp->set_update_mode(SubViewport::UPDATE_ONCE);
	ColorRect *rect = memnew(ColorRect);
	rect->set_size(Vector2(p_width, p_height));
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(p_shader);
	Array keys = p_params.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		material->set_shader_parameter(StringName(String(keys[i])), p_params[keys[i]]);
	}
	rect->set_material(material);
	vp->add_child(rect);
	p_host->add_child(vp);
	BakeJob *job = memnew(BakeJob);
	job->viewport = vp;
	job->done = p_done;
	p_host->add_child(job);
	RenderingServer::get_singleton()->connect("frame_post_draw", Callable(job, "_tick"));
}

void BakeTicket::_bind_methods() {
	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::NIL, "result")));
}

Signal BakeTicket::open(Node *p_host, std::function<void(std::function<void(const Variant &)>)> p_start) {
	BakeTicket *ticket = memnew(BakeTicket);
	p_host->add_child(ticket);
	const uint64_t id = ticket->get_instance_id();
	p_start([id](const Variant &p_result) {
		BakeTicket *t = Object::cast_to<BakeTicket>(ObjectDB::get_instance(id));
		if (t != nullptr) {
			t->call_deferred("emit_signal", "finished", p_result); // (deferred: a bake that needs no frame must still finish after the caller awaits)
			t->call_deferred("queue_free");
		}
	});
	return Signal(ticket, "finished");
}

// ---------------------------------------------------------------------------------------------------------
// ColourMatch

namespace {
struct MatchFit {
	const char *name;
	float mean[3];
	float gain[3];
	float low;
	float detail;
	float sat;
};
const MatchFit MATCH_FITS[] = {
	{ "gravel_soil", { 0.2201f, 0.1983f, 0.2195f }, { 1.7719f, 1.7836f, 1.4102f }, 1.600f, 1.600f, 2.000f },
	{ "plate_rock_pitted_mossy", { 0.7708f, 0.6010f, 0.4757f }, { 0.9929f, 1.0180f, 0.9730f }, 0.668f, 1.126f, 0.678f },
	{ "palm_tree_bark", { 0.6193f, 0.5716f, 0.5128f }, { 0.9892f, 0.9879f, 0.9872f }, 1.408f, 1.600f, 1.026f },
	{ "oak_wood_planks", { 0.6282f, 0.4525f, 0.3202f }, { 1.0122f, 1.0181f, 1.0232f }, 0.751f, 0.732f, 1.015f },
	{ "pine_bark", { 0.4295f, 0.3099f, 0.2535f }, { 0.9361f, 1.0498f, 0.9940f }, 0.304f, 0.400f, 0.500f },
	{ "red_soil", { 0.5821f, 0.4750f, 0.4015f }, { 0.9808f, 0.9914f, 0.9642f }, 1.098f, 1.046f, 0.772f },
	{ "bark_willow_02", { 0.4943f, 0.4382f, 0.3840f }, { 1.0498f, 1.0557f, 1.0644f }, 1.273f, 1.020f, 1.064f },
	{ "trident_maple_bark", { 0.2841f, 0.2166f, 0.1463f }, { 1.0774f, 1.1015f, 1.1503f }, 0.940f, 0.913f, 1.104f },
	{ "japanese_cedar_bark", { 0.3343f, 0.2591f, 0.1923f }, { 0.8438f, 0.7986f, 0.7284f }, 0.529f, 0.491f, 1.083f },
	{ "tree_bark_03", { 0.5496f, 0.5317f, 0.3907f }, { 1.0169f, 0.9952f, 1.0187f }, 1.127f, 1.012f, 1.261f },
	{ "forest_leaves_03", { 0.2466f, 0.1887f, 0.0995f }, { 1.0952f, 1.1200f, 1.2517f }, 0.847f, 1.298f, 1.134f },
	{ "rock_face_04", { 0.3072f, 0.2554f, 0.1968f }, { 1.0793f, 1.0941f, 1.1247f }, 1.066f, 1.206f, 1.131f },
	{ "rock_08", { 0.4928f, 0.4241f, 0.3323f }, { 1.1299f, 1.1510f, 1.1927f }, 0.515f, 0.949f, 1.152f },
	{ "rock_06", { 0.5235f, 0.4121f, 0.3035f }, { 0.9418f, 0.9248f, 0.9008f }, 0.707f, 1.162f, 0.932f },
};
bool match_enabled = true; // off while the fits are measured (square_compare --no-match)
} // namespace

void ColourMatch::_bind_methods() {
	ClassDB::bind_static_method("ColourMatch", D_METHOD("is_enabled"), &ColourMatch::is_enabled);
	ClassDB::bind_static_method("ColourMatch", D_METHOD("set_enabled", "value"), &ColourMatch::set_enabled);
}

bool ColourMatch::is_enabled() {
	return match_enabled;
}

void ColourMatch::set_enabled(bool p_value) {
	match_enabled = p_value;
}

// `p_name` is the photograph's name. Hands over `p_image` itself when nothing applies.
void ColourMatch::apply(Node *p_host, const Ref<Image> &p_image, const String &p_name, ImageDone p_done) {
	const MatchFit *fit = nullptr;
	if (match_enabled) {
		const CharString utf8 = p_name.utf8();
		for (const MatchFit &candidate : MATCH_FITS) {
			if (std::strcmp(candidate.name, utf8.get_data()) == 0) {
				fit = &candidate;
				break;
			}
		}
	}
	if (fit == nullptr) {
		p_done(p_image);
		return;
	}
	const int size = p_image->get_width();
	Ref<Image> source = p_image->duplicate();
	source->convert(Image::FORMAT_RGBA8);
	source->generate_mipmaps();
	Dictionary params;
	params["src"] = ImageTexture::create_from_image(source);
	params["lod"] = std::log((double)size / 32.0) / std::log(2.0);
	params["mean_value"] = Vector3(fit->mean[0], fit->mean[1], fit->mean[2]);
	params["mean_gain"] = Vector3(fit->gain[0], fit->gain[1], fit->gain[2]);
	params["low_gain"] = fit->low;
	params["detail_gain"] = fit->detail;
	params["sat_gain"] = fit->sat;
	BakeJob::render(p_host, shader_at("colour_match.gdshader"), params, size, size, true, p_done);
}

// ---------------------------------------------------------------------------------------------------------
// The fits (data)

#define FITS_CLASS(CLS)                                                                           \
	void CLS::_bind_methods() {                                                                   \
		ClassDB::bind_static_method(#CLS, D_METHOD("fits"), &CLS::fits);                          \
		ClassDB::bind_static_method(#CLS, D_METHOD("keys"), &CLS::keys);                          \
	}                                                                                             \
	Dictionary CLS::fits() { return CLS##_data(); }                                               \
	Array CLS::keys() { return CLS##_keys(); }
FITS_CLASS(BarkFits)
FITS_CLASS(RockFits)
FITS_CLASS(PlateFits)
FITS_CLASS(LumpFits)
FITS_CLASS(LitterFits)
FITS_CLASS(RingFits)
FITS_CLASS(ChipFits)
FITS_CLASS(SoilFits)
FITS_CLASS(WoodFits)
#undef FITS_CLASS

void BoulderFeatures::_bind_methods() {
	ClassDB::bind_static_method("BoulderFeatures", D_METHOD("swell_size"), &BoulderFeatures::swell_size);
	ClassDB::bind_static_method("BoulderFeatures", D_METHOD("lobe_stride"), &BoulderFeatures::lobe_stride);
	ClassDB::bind_static_method("BoulderFeatures", D_METHOD("speck_stride"), &BoulderFeatures::speck_stride);
	ClassDB::bind_static_method("BoulderFeatures", D_METHOD("lobes"), &BoulderFeatures::lobes);
	ClassDB::bind_static_method("BoulderFeatures", D_METHOD("specks"), &BoulderFeatures::specks);
	ClassDB::bind_static_method("BoulderFeatures", D_METHOD("swell"), &BoulderFeatures::swell);
}
PackedFloat32Array BoulderFeatures::lobes() { return BoulderFeatures_lobes_data(); }
PackedFloat32Array BoulderFeatures::specks() { return BoulderFeatures_specks_data(); }
PackedFloat32Array BoulderFeatures::swell() { return BoulderFeatures_swell_data(); }

// ---------------------------------------------------------------------------------------------------------
// BoulderParams

namespace {
std::vector<float> boulder_values;
bool boulder_values_set = false;
} // namespace

void BoulderParams::_bind_methods() {
	ClassDB::bind_static_method("BoulderParams", D_METHOD("list"), &BoulderParams::list);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("live_when_traced"), &BoulderParams::live_when_traced);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("switches"), &BoulderParams::switches);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("defaults"), &BoulderParams::defaults);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("as_packed"), &BoulderParams::as_packed);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("get_values"), &BoulderParams::get_values);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("set_values", "values"), &BoulderParams::set_values);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("get_value", "index"), &BoulderParams::get_value);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("set_value", "index", "value"), &BoulderParams::set_value);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("is_live", "entry_name"), &BoulderParams::is_live);
	ClassDB::bind_static_method("BoulderParams", D_METHOD("traced_index"), &BoulderParams::traced_index);
}

Array BoulderParams::list() { return BoulderParams_list_data(); }
Array BoulderParams::live_when_traced() { return BoulderParams_live_data(); }
Array BoulderParams::switches() { return BoulderParams_switches_data(); }

PackedFloat32Array BoulderParams::defaults() {
	const Array entries = list();
	PackedFloat32Array out;
	for (int64_t i = 0; i < entries.size(); i++) {
		const Array entry = entries[i];
		out.push_back((float)(double)entry[1]);
	}
	return out;
}

PackedFloat32Array BoulderParams::get_values() {
	if (!boulder_values_set) {
		const PackedFloat32Array d = defaults();
		boulder_values.assign(d.ptr(), d.ptr() + d.size());
		boulder_values_set = true;
	}
	PackedFloat32Array out;
	out.resize((int64_t)boulder_values.size());
	for (size_t i = 0; i < boulder_values.size(); i++) {
		out.set((int64_t)i, boulder_values[i]);
	}
	return out;
}

PackedFloat32Array BoulderParams::as_packed() {
	return get_values();
}

void BoulderParams::set_values(const PackedFloat32Array &p_values) {
	boulder_values.assign(p_values.ptr(), p_values.ptr() + p_values.size());
	boulder_values_set = true;
}

double BoulderParams::get_value(int64_t p_index) {
	get_values();
	return p_index >= 0 && p_index < (int64_t)boulder_values.size() ? boulder_values[p_index] : 0.0;
}

void BoulderParams::set_value(int64_t p_index, double p_value) {
	get_values();
	if (p_index >= 0 && p_index < (int64_t)boulder_values.size()) {
		boulder_values[p_index] = (float)p_value;
	}
}

// Whether a slider changes the bake in the current mode: with the traced features on only the LIVE_WHEN_TRACED ones do, with them off the
// others (the old procedural controls) do instead.
bool BoulderParams::is_live(const String &p_name) {
	const bool traced = get_value(traced_index()) > 0.5;
	return live_when_traced().has(p_name) || !traced;
}

int64_t BoulderParams::traced_index() {
	const Array entries = list();
	for (int64_t i = 0; i < entries.size(); i++) {
		const Array entry = entries[i];
		if (String(entry[0]) == "traced_features") {
			return i;
		}
	}
	return 0;
}

// ---------------------------------------------------------------------------------------------------------
// TileBaker and the simple bakers

void TileBaker::common_params(Dictionary &p_params, const Dictionary &p_fit, double p_seed) {
	p_params["p"] = p_fit["params"];
	p_params["tile_cm"] = p_fit["tile_cm"];
	p_params["height_range"] = p_fit["height_range"];
	p_params["ramp"] = colours_of(p_fit["ramp"]);
	p_params["seed"] = p_seed;
}

// The six bakers that only differ in shader, fit table and colour-match name.
#define SIMPLE_BAKER(CLS, FITS, SHADER, MATCH_EXPR)                                                                                 \
	void CLS::_bind_methods() {                                                                                                     \
		ClassDB::bind_method(D_METHOD("bake", "name", "seed_value"), &CLS::bake, DEFVAL(1.0));                                      \
	}                                                                                                                               \
	Signal CLS::bake(const String &p_name, double p_seed) {                                                                         \
		return BakeTicket::open(this, [this, p_name, p_seed](std::function<void(const Variant &)> p_emit) {                         \
			bake_async(p_name, p_seed, [p_emit](Ref<Image> p_image) { p_emit(p_image); });                                          \
		});                                                                                                                         \
	}                                                                                                                               \
	void CLS::bake_async(const String &p_name, double p_seed, ImageDone p_done) {                                                   \
		const Dictionary fit = Dictionary(FITS::fits())[p_name];                                                                    \
		Dictionary params;                                                                                                          \
		common_params(params, fit, p_seed);                                                                                         \
		Node *host = this;                                                                                                          \
		const String match_name = MATCH_EXPR;                                                                                       \
		BakeJob::render(this, shader_at(SHADER), params, SIZE, SIZE, true, [host, match_name, p_done](Ref<Image> p_image) {         \
			ColourMatch::apply(host, p_image, match_name, p_done);                                                                  \
		});                                                                                                                         \
	}

SIMPLE_BAKER(RingBaker, RingFits, "ring_bake.gdshader", p_name)
SIMPLE_BAKER(ChipBaker, ChipFits, "chip_bake.gdshader", p_name)

void WoodBaker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("bake", "name", "seed_value"), &WoodBaker::bake, DEFVAL(1.0));
}
Signal WoodBaker::bake(const String &p_name, double p_seed) {
	return BakeTicket::open(this, [this, p_name, p_seed](std::function<void(const Variant &)> p_emit) {
		bake_async(p_name, p_seed, [p_emit](Ref<Image> p_image) { p_emit(p_image); });
	});
}
void WoodBaker::bake_async(const String &p_name, double p_seed, ImageDone p_done) {
	const Dictionary fit = Dictionary(WoodFits::fits())[p_name];
	Dictionary params;
	common_params(params, fit, p_seed);
	Node *host = this;
	BakeJob::render(this, shader_at("wood_bake.gdshader"), params, SIZE, SIZE, true, [host, p_name, p_done](Ref<Image> p_image) {
		ColourMatch::apply(host, p_image, p_name, p_done);
	});
}

void SoilBaker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("bake", "name", "seed_value"), &SoilBaker::bake, DEFVAL(1.0));
}
Signal SoilBaker::bake(const String &p_name, double p_seed) {
	return BakeTicket::open(this, [this, p_name, p_seed](std::function<void(const Variant &)> p_emit) {
		bake_async(p_name, p_seed, [p_emit](Ref<Image> p_image) { p_emit(p_image); });
	});
}
void SoilBaker::bake_async(const String &p_name, double p_seed, ImageDone p_done) {
	const Dictionary fit = Dictionary(SoilFits::fits())[p_name];
	Dictionary params;
	params["p"] = fit["params"];
	params["tile_cm"] = fit["tile_cm"];
	params["height_range"] = fit["height_range"];
	params["sand_colour"] = vec3_of(fit["sand"]);
	params["red_colour"] = vec3_of(fit["red"]);
	params["red_share"] = fit["red_share"];
	params["seed"] = p_seed;
	Node *host = this;
	BakeJob::render(this, shader_at("soil_bake.gdshader"), params, SIZE, SIZE, true, [host, p_name, p_done](Ref<Image> p_image) {
		ColourMatch::apply(host, p_image, p_name, p_done);
	});
}

void PlateBaker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("bake", "name", "seed_value"), &PlateBaker::bake, DEFVAL(1.0));
}
Signal PlateBaker::bake(const String &p_name, double p_seed) {
	return BakeTicket::open(this, [this, p_name, p_seed](std::function<void(const Variant &)> p_emit) {
		bake_async(p_name, p_seed, [p_emit](Ref<Image> p_image) { p_emit(p_image); });
	});
}
// how much each plate takes its tone from the 16 x 16 picture of the photograph (0: procedural)
void PlateBaker::bake_async(const String &p_name, double p_seed, ImageDone p_done) {
	const double GUIDE_MIX = 0.55;
	const double PALETTE_MIX = 0.85; // how much each plate takes its own colour from the photograph's palette
	const Dictionary fit = Dictionary(PlateFits::fits())[p_name];
	Dictionary params;
	params["p"] = fit["params"];
	params["tile_cm"] = fit["tile_cm"];
	// the shader adds a dome and weathering to each plate, and the guide lifts plates: widen the range so the tops are not clipped flat
	const Vector2 range_fit = fit["height_range"];
	params["height_range"] = Vector2(range_fit.x - 0.5f * (range_fit.y - range_fit.x), range_fit.y + 0.7f * (range_fit.y - range_fit.x));
	params["ramp"] = colours_of(fit["ramp"]);
	params["seed"] = p_seed;
	params["flat_rock"] = p_name == "pine_bark" ? 0.0 : 0.85;
	params["guide"] = fit["guide"];
	params["guide_mix"] = GUIDE_MIX;
	params["palette"] = colours_of(fit["palette"]);
	const Array shares = fit["palette_shares"];
	params["palette_shares"] = Vector3(shares[0], shares[1], shares[2]);
	params["palette_mix"] = PALETTE_MIX;
	Node *host = this;
	const String match_name = String("plate_") + p_name;
	BakeJob::render(this, shader_at("plate_bake.gdshader"), params, SIZE, SIZE, true, [host, match_name, p_done](Ref<Image> p_image) {
		ColourMatch::apply(host, p_image, match_name, p_done);
	});
}

// ---------------------------------------------------------------------------------------------------------
// BarkBaker

namespace {
const std::map<std::string, double> DEPTH_BOOST = { { "pine_bark", 0.4 }, { "tree_bark_03", 0.5 } }; // deeper fissures for the craggy barks
const std::map<std::string, double> HEIGHT_SPREAD = { { "pine_bark", 2.2 }, { "japanese_cedar_bark", 1.6 } };
const std::map<std::string, double> EDGE_DARK = { { "pine_bark", 0.8 }, { "tree_bark_03", 0.4 } };
const std::map<std::string, double> BRIGHTNESS = { { "forest_leaves_03", 0.72 }, { "pine_bark", 0.92 }, { "tree_bark_03", 1.3 },
	{ "trident_maple_bark", 0.52 }, { "japanese_cedar_bark", 0.62 }, { "bark_willow_02", 0.92 } };
const std::map<std::string, double> GROOVED_EDGE = { { "bark_willow_02", 0.6 }, { "trident_maple_bark", 0.5 }, { "japanese_cedar_bark", 0.4 } };
const std::map<std::string, double> GROOVED_BRIGHTNESS = { { "bark_willow_02", 1.0 }, { "trident_maple_bark", 0.8 }, { "japanese_cedar_bark", 0.85 } };
const std::map<std::string, double> FLATTEN = { { "pine_bark", 0.0 }, { "tree_bark_03", 0.8 }, { "japanese_cedar_bark", 0.45 },
	{ "trident_maple_bark", 0.3 }, { "bark_willow_02", 0.4 } };
const std::map<std::string, double> GROOVED_FLATTEN = { { "bark_willow_02", 0.3 }, { "trident_maple_bark", 0.0 }, { "japanese_cedar_bark", 0.4 } };
const double CRISP = 1.0;
const std::map<std::string, double> FINE_MOTTLE = { { "trident_maple_bark", 0.4 }, { "japanese_cedar_bark", 0.15 }, { "bark_willow_02", 0.15 } };
const std::map<std::string, double> DESATURATE = { { "tree_bark_03", 0.32 }, { "japanese_cedar_bark", 0.25 }, { "pine_bark", -0.45 } };
const std::map<std::string, double> MOSS = { { "tree_bark_03", 0.55 } };
const std::map<std::string, double> PALETTE_MIX_OF = { { "pine_bark", 1.0 }, { "forest_leaves_03", 0.9 } };
} // namespace

void BarkBaker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("bake", "name", "seed_value", "source"), &BarkBaker::bake, DEFVAL(1.0), DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("make_array", "all_fits"), &BarkBaker::make_array, DEFVAL(false));
}

Signal BarkBaker::bake(const String &p_name, double p_seed, const Dictionary &p_source) {
	return BakeTicket::open(this, [this, p_name, p_seed, p_source](std::function<void(const Variant &)> p_emit) {
		bake_async(p_name, p_seed, p_source, [p_emit](Ref<Image> p_image) { p_emit(p_image); });
	});
}

Signal BarkBaker::make_array(bool p_all_fits) {
	return BakeTicket::open(this, [this, p_all_fits](std::function<void(const Variant &)> p_emit) {
		make_array_async(p_all_fits, [p_emit](Ref<Texture2DArray> p_array) { p_emit(p_array); });
	});
}

// The tile of one fitted bark (`name` is a key of BarkFits.fits()) as an Image (RGBA8).
void BarkBaker::bake_async(const String &p_name, double p_seed, const Dictionary &p_source, ImageDone p_done) {
	const Dictionary source_fits = p_source.is_empty() ? BarkFits::fits() : p_source;
	const Dictionary fit = source_fits[p_name];
	Dictionary params;
	common_params(params, fit, p_seed);
	params["int_hash"] = has_env("PLANET_BARK_INT_HASH"); // (parity tests with tools/bark/torch_bark.py)
	if (fit.has("palette")) {
		PackedVector3Array palette;
		if (p_name == "pine_bark") { // the photograph's real flake colours where the fitted palette came out a near-monochrome brown
			palette = colours_of(A({ Color(0.74f, 0.28f, 0.1f), Color(0.5f, 0.4f, 0.37f), Color(0.28f, 0.23f, 0.14f) }));
			params["palette_shares"] = Vector3(0.3f, 0.4f, 0.3f);
		} else {
			palette = colours_of(fit["palette"]);
			const Array shares = fit["palette_shares"];
			params["palette_shares"] = Vector3(shares[0], shares[1], shares[2]);
		}
		params["palette"] = palette;
		params["palette_mix"] = lookup(PALETTE_MIX_OF, p_name, 0.0);
		params["palette_flat"] = p_name == "forest_leaves_03" ? 1.0 : 0.0;
	}
	double brightness = lookup(BRIGHTNESS, p_name, 1.0);
	double edge = lookup(EDGE_DARK, p_name, 0.0);
	double flat = lookup(FLATTEN, p_name, 0.0);
	if (has_env("PLANET_BARK_GROOVES")) {
		brightness = lookup(GROOVED_BRIGHTNESS, p_name, brightness);
		edge = lookup(GROOVED_EDGE, p_name, edge);
		flat = lookup(GROOVED_FLATTEN, p_name, flat);
	}
	params["crisp"] = p_name != "forest_leaves_03" ? CRISP : 0.55;
	params["fine_mottle"] = lookup(FINE_MOTTLE, p_name, 0.0);
	params["moss_share"] = lookup(MOSS, p_name, 0.0);
	params["desaturate"] = lookup(DESATURATE, p_name, 0.0);
	params["flatten"] = flat;
	params["brightness"] = brightness;
	params["edge_dark"] = edge;
	params["depth_boost"] = lookup(DEPTH_BOOST, p_name, 0.0);
	params["alpha_map"] = Vector3((real_t)((double)fit.get("alpha_scale", 1.0) * lookup(HEIGHT_SPREAD, p_name, 1.0)), (real_t)(double)fit.get("alpha_from", 0.5), (real_t)(double)fit.get("alpha_to", 0.5));
	params["mean_colour"] = vec3_of(fit["mean"]);
	params["shading"] = Vector3(fit["gain"], fit["mottle"], 0.18f);
	Node *host = this;
	BakeJob::render(this, shader_at("bark_bake.gdshader"), params, SIZE, SIZE, true, [host, p_name, p_done](Ref<Image> p_image) {
		ColourMatch::apply(host, p_image, p_name, p_done);
	});
}

// A slot of the photographed atlas (a 3 x 2 grid): cut from the raw png when it is there (the editor); an exported game only has the imported
// texture array of the same six slices, compressed, so the slot is read from that.
Ref<Image> BarkBaker::atlas_slot(const Ref<Image> &p_atlas, const String &p_path, int p_slot) {
	if (p_atlas.is_valid()) {
		return p_atlas->get_region(Rect2i((p_slot % 3) * SIZE, (p_slot / 3) * SIZE, SIZE, SIZE));
	}
	Ref<TextureLayered> imported = ResourceLoader::get_singleton()->load(p_path);
	Ref<Image> image = imported->get_layer_data(p_slot);
	if (image->is_compressed()) {
		image->decompress();
	}
	image->convert(Image::FORMAT_RGBA8);
	return image;
}

namespace {
struct ArrayRun {
	TypedArray<Image> layers;
	Ref<Image> atlas;
	String atlas_path;
	std::map<int, Ref<Image>> plate_images;
	std::map<int, String> baked; // slot -> fit name
	Dictionary fits;
	std::function<void(int)> step;
};
} // namespace

// The six-slot bark array of the plant shader: the fitted procedural barks baked into their slots and the photographed atlas kept in the others
// (slots: oak, pine, ash, maple, palm, cedar).
void BarkBaker::make_array_async(bool p_all_fits, std::function<void(Ref<Texture2DArray>)> p_done) {
	auto run = std::make_shared<ArrayRun>();
	run->atlas_path = "res://assets/textures/bark/bark_atlas.png";
	if (FileAccess::file_exists(run->atlas_path)) { // (an export has no raw png)
		run->atlas = Image::load_from_file(run->atlas_path);
	}
	run->fits = BarkFits::fits();
	// only the barks whose procedural look has been judged as good as the photograph (willow so far)
	run->baked = { { 0, "bark_willow_02" }, { 3, "trident_maple_bark" }, { 5, "japanese_cedar_bark" } };
	if (p_all_fits) { // (the viewer: every fitted bark, to compare with the photographs)
		run->baked = { { 0, "bark_willow_02" }, { 1, "pine_bark" }, { 2, "tree_bark_03" }, { 3, "trident_maple_bark" }, { 5, "japanese_cedar_bark" } };
	}
	if (has_env("PLANET_PROCEDURAL_ASH")) {
		run->baked[2] = "tree_bark_03";
	}
	if (has_env("PLANET_PROCEDURAL_PINE")) {
		run->baked[1] = "pine_bark";
	}
	const uint64_t self_id = get_instance_id();
	run->step = [run, self_id, p_done](int slot) {
		BarkBaker *self = Object::cast_to<BarkBaker>(ObjectDB::get_instance(self_id));
		if (self == nullptr) {
			return;
		}
		if (slot == 6) {
			Ref<Texture2DArray> array;
			array.instantiate();
			array->create_from_images(run->layers);
			std::function<void(Ref<Texture2DArray>)> done = p_done;
			run->layers.clear();
			done(array);
			return;
		}
		auto finish_slot = [run, slot](Ref<Image> p_image) {
			p_image->generate_mipmaps();
			run->layers.push_back(p_image);
			std::function<void(int)> next = run->step;
			next(slot + 1);
		};
		Ref<Image> image;
		auto plate = run->plate_images.find(slot);
		if (plate != run->plate_images.end()) {
			image = plate->second;
		}
		auto name = run->baked.find(slot);
		if (name != run->baked.end() && run->fits.has(name->second)) {
			self->bake_async(name->second, 1.0, Dictionary(), finish_slot);
			return;
		}
		if (image.is_null()) {
			image = atlas_slot(run->atlas, run->atlas_path, slot);
		}
		finish_slot(image);
	};
	if (p_all_fits || has_env("PLANET_PROCEDURAL_PALM")) {
		RingBaker *rings = memnew(RingBaker); // (the palm: ring bands, not flakes)
		add_child(rings);
		rings->bake_async("palm_tree_bark", 1.0, [run](Ref<Image> p_image) {
			run->plate_images[4] = p_image;
			std::function<void(int)> first = run->step;
			first(0);
		});
	} else {
		std::function<void(int)> first = run->step;
		first(0);
	}
}

// ---------------------------------------------------------------------------------------------------------
// RockBaker

void RockBaker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("bake", "name", "seed_value"), &RockBaker::bake, DEFVAL(1.0));
	ClassDB::bind_method(D_METHOD("make_array"), &RockBaker::make_array);
}

Signal RockBaker::bake(const String &p_name, double p_seed) {
	return BakeTicket::open(this, [this, p_name, p_seed](std::function<void(const Variant &)> p_emit) {
		bake_async(p_name, p_seed, [p_emit](Ref<Image> p_image) { p_emit(p_image); });
	});
}

Signal RockBaker::make_array() {
	return BakeTicket::open(this, [this](std::function<void(const Variant &)> p_emit) {
		make_array_async([p_emit](Ref<Texture2DArray> p_array) { p_emit(p_array); });
	});
}

// The tile of one fitted rock (`name` is a key of RockFits.fits()) as an Image (RGBA8).
void RockBaker::bake_async(const String &p_name, double p_seed, ImageDone p_done) {
	const Dictionary fit = Dictionary(RockFits::fits())[p_name];
	Dictionary params;
	common_params(params, fit, p_seed);
	params["mean_colour"] = vec3_of(fit["mean"]);
	params["shading"] = Vector3(fit["gain"], fit["mottle"], 0.0f);
	BakeJob::render(this, shader_at("rock_bake.gdshader"), params, SIZE, SIZE, true, p_done);
}

namespace {
struct RockRun {
	TypedArray<Image> layers;
	Ref<Image> atlas;
	String atlas_path;
	std::map<int, String> baked;
	std::map<int, String> lump_slots;
	Dictionary fits;
	LumpBaker *lumps = nullptr;
	PlateBaker *cells = nullptr;
	std::function<void(int)> step;
};

// PLANET_LUMP_SLOTS=0,2 limits the procedural lumps to those slots (a test switch to judge one rock alone); unset: all four.
bool lump_wanted(int p_slot) {
	const String only = OS::get_singleton()->get_environment("PLANET_LUMP_SLOTS");
	return only == "" || only.split(",").has(String::num_int64(p_slot));
}
} // namespace

// The six-slot rock array of the plant shader: the fitted procedural rocks baked into their slots, the photographed atlas kept in the others.
void RockBaker::make_array_async(std::function<void(Ref<Texture2DArray>)> p_done) {
	auto run = std::make_shared<RockRun>();
	run->atlas_path = "res://assets/textures/rock/rock_atlas.png";
	if (FileAccess::file_exists(run->atlas_path)) {
		run->atlas = Image::load_from_file(run->atlas_path);
	}
	run->fits = RockFits::fits();
	if (has_env("PLANET_PROCEDURAL_ROCKS")) { // (the blocks-and-cracks fits: not good yet)
		const Array names = run->fits.keys();
		for (int64_t i = 0; i < names.size(); i++) {
			const Dictionary fit = run->fits[names[i]];
			run->baked[(int)(int64_t)fit["slot"]] = String(names[i]);
		}
	}
	run->lumps = memnew(LumpBaker); // (smooth lumps: the rock face, the two mottled boulders)
	add_child(run->lumps);
	run->lump_slots = { { 0, "rock_boulder_dry" }, { 1, "rock_face_04" }, { 2, "rock_08" }, { 3, "rock_06" } };
	run->cells = memnew(PlateBaker); // (rounded cells with a crack network: the pitted mossy rock, slot 4)
	add_child(run->cells);
	const uint64_t self_id = get_instance_id();
	run->step = [run, self_id, p_done](int slot) {
		RockBaker *self = Object::cast_to<RockBaker>(ObjectDB::get_instance(self_id));
		if (self == nullptr) {
			return;
		}
		if (slot == 6) {
			Ref<Texture2DArray> array;
			array.instantiate();
			array->create_from_images(run->layers);
			run->lumps->queue_free();
			run->cells->queue_free();
			std::function<void(Ref<Texture2DArray>)> done = p_done;
			run->layers.clear();
			done(array);
			return;
		}
		auto finish_slot = [run, slot](Ref<Image> p_image) {
			p_image->generate_mipmaps();
			run->layers.push_back(p_image);
			std::function<void(int)> next = run->step;
			next(slot + 1);
		};
		if (slot == 4 && has_env("PLANET_PROCEDURAL_CELLS")) {
			run->cells->bake_async("rock_pitted_mossy", 1.0, finish_slot);
		} else if (run->lump_slots.count(slot) && has_env("PLANET_PROCEDURAL_LUMPS") && lump_wanted(slot)) {
			run->lumps->bake_async(run->lump_slots[slot], 1.0, finish_slot);
		} else if (run->baked.count(slot)) {
			self->bake_async(run->baked[slot], 1.0, finish_slot);
		} else {
			finish_slot(BarkBaker::atlas_slot(run->atlas, run->atlas_path, slot));
		}
	};
	std::function<void(int)> first = run->step;
	first(0);
}

// ---------------------------------------------------------------------------------------------------------
// LumpBaker

namespace {
const std::map<std::string, double> STAIN_AMOUNT = { { "rock_06", 1.0 } }; // how much of the photograph's staining each rock shows
const double GUIDE_MIX = 0.8; // how much the lumps follow the 16 x 16 picture of the photograph (0: fully procedural)
const std::map<std::string, double> GUIDE_MIX_OF = { { "rock_boulder_dry", 0.0 } };
const std::map<std::string, double> CALM = { { "rock_boulder_dry", 1.0 } };
const std::map<std::string, double> WIGGLE_CRACKS = { { "rock_08", 0.07 } };
const std::map<std::string, double> RIM_LOBES = { { "rock_boulder_dry", 0.045 } };

const int EDGE_RADIUS = 7; // px a point's step profile reaches either side of the edge
const double EDGE_TANGENT_SIGMA = 3.5; // px along the edge
const double EDGE_RISE = 1.6; // px: how sharp the step is across the edge
const double EDGE_STEP_MAX = 0.25; // the step byte 255 (extract_edges.py)
const double EDGE_SPACING = 3.0; // px between the points along a curve

int posmod_i(int p_a, int p_n) {
	return ((p_a % p_n) + p_n) % p_n;
}

Ref<Image> float_image(const std::vector<float> &p_field, int p_size, int p_resolution) {
	PackedByteArray bytes;
	bytes.resize((int64_t)p_field.size() * 4);
	std::memcpy(bytes.ptrw(), p_field.data(), p_field.size() * 4);
	Ref<Image> image = Image::create_from_data(p_size, p_size, false, Image::FORMAT_RF, bytes);
	if (p_resolution != p_size) { // (the stored points are on the 1024 grid: the field is drawn there, then enlarged)
		image->resize(p_resolution, p_resolution, Image::INTERPOLATE_BILINEAR);
	}
	return image;
}
} // namespace

void LumpBaker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_resolution"), &LumpBaker::get_resolution);
	ClassDB::bind_method(D_METHOD("set_resolution", "value"), &LumpBaker::set_resolution);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "resolution"), "set_resolution", "get_resolution");
	ClassDB::bind_method(D_METHOD("bake", "name", "seed_value"), &LumpBaker::bake, DEFVAL(1.0));
	ClassDB::bind_method(D_METHOD("derive_map", "baked", "mode"), &LumpBaker::derive_map);
}

Signal LumpBaker::bake(const String &p_name, double p_seed) {
	return BakeTicket::open(this, [this, p_name, p_seed](std::function<void(const Variant &)> p_emit) {
		bake_async(p_name, p_seed, [p_emit](Ref<Image> p_image) { p_emit(p_image); });
	});
}

Signal LumpBaker::derive_map(const Ref<Image> &p_baked, int p_mode) {
	return BakeTicket::open(this, [this, p_baked, p_mode](std::function<void(const Variant &)> p_emit) {
		derive_map_async(p_baked, p_mode, [p_emit](Ref<Image> p_image) { p_emit(p_image); });
	});
}

double LumpBaker::guide_mix(const String &p_name) {
	if (p_name == "rock_boulder_dry" && BoulderParams::get_value(29) > 0.5) {
		return 0.8; // (the traced lobes carry the layout; the guide gives the big swells)
	}
	return lookup(GUIDE_MIX_OF, p_name, GUIDE_MIX);
}

// A variation of the traced boulder: its layout comes from the photograph, so the seed also rolls the tile by a random offset (the tile wraps)
// and turns it by a random one of the eight flips and quarter turns.
Ref<Image> LumpBaker::vary(const Ref<Image> &p_image, double p_seed) {
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed((int64_t)(p_seed * 1000.0) + 7919);
	const int size = p_image->get_width();
	Ref<Image> rolled = Image::create(size, size, false, p_image->get_format());
	const int dx = rng->randi_range(0, size - 1);
	const int dy = rng->randi_range(0, size - 1);
	const int offsets[2] = { 0, size };
	for (int oy : offsets) {
		for (int ox : offsets) {
			rolled->blit_rect(p_image, Rect2i(0, 0, size, size), Vector2i(dx - ox, dy - oy));
		}
	}
	if (rng->randf() < 0.5) {
		rolled->rotate_90(CLOCKWISE);
	}
	if (rng->randf() < 0.5) {
		rolled->flip_x();
	}
	if (rng->randf() < 0.5) {
		rolled->flip_y();
	}
	return rolled;
}

// The traced lobes (outlines) and pits as two float textures (BoulderFeatures, generated).
void LumpBaker::set_features(const Ref<ShaderMaterial> &p_material) {
	const int stride = (int)BoulderFeatures::lobe_stride();
	const PackedFloat32Array data = BoulderFeatures::lobes();
	const int count = (int)data.size() / stride;
	lobe_count = count;
	Ref<Image> lobes = Image::create(2 + 48 + 1, std::max(count, 1), false, Image::FORMAT_RGBAF);
	for (int row = 0; row < count; row++) {
		const int base = row * stride;
		lobes->set_pixel(0, row, Color(data[base], data[base + 1], data[base + 2], data[base + 3]));
		lobes->set_pixel(1, row, Color(data[base + 4], data[base + 5], data[base + 6], data[base + 7]));
		for (int k = 0; k < 48; k++) {
			lobes->set_pixel(2 + k, row, Color(data[base + 8 + 2 * k], data[base + 9 + 2 * k], 0, 0));
		}
		lobes->set_pixel(50, row, Color(data[base + 104], data[base + 105], data[base + 106], 1.0f));
	}
	const PackedFloat32Array points = BoulderFeatures::specks();
	const int speck_count = (int)points.size() / (int)BoulderFeatures::speck_stride();
	Ref<Image> specks = Image::create(std::max(speck_count, 1), 1, false, Image::FORMAT_RGBAF);
	for (int i = 0; i < speck_count; i++) {
		const int at = i * (int)BoulderFeatures::speck_stride();
		specks->set_pixel(i, 0, Color(points[at], points[at + 1], points[at + 2], points[at + 3]));
	}
	lobe_tex = ImageTexture::create_from_image(lobes);
	p_material->set_shader_parameter("lobe_tex", lobe_tex);
	p_material->set_shader_parameter("speck_tex", ImageTexture::create_from_image(specks));
	p_material->set_shader_parameter("n_lobes", (int64_t)count);
	p_material->set_shader_parameter("n_specks", (int64_t)speck_count);
	const int grid = (int)BoulderFeatures::swell_size();
	const PackedFloat32Array values = BoulderFeatures::swell();
	Ref<Image> swell = Image::create(grid, grid, false, Image::FORMAT_RF);
	for (int y = 0; y < grid; y++) {
		for (int x = 0; x < grid; x++) {
			swell->set_pixel(x, y, Color(values[y * grid + x], 0, 0, 0));
		}
	}
	crack_tex = crack_texture();
	p_material->set_shader_parameter("crack_tex", crack_tex);
	edge_tex = edge_texture();
	p_material->set_shader_parameter("edge_tex", edge_tex);
	const PackedByteArray rgb = FileAccess::get_file_as_bytes("res://systems/world_gen/boulder_colour.bin");
	const int colour_grid = (int)std::sqrt((double)rgb.size() / 3.0);
	Ref<Image> grid_image = Image::create_from_data(colour_grid, colour_grid, false, Image::FORMAT_RGB8, rgb);
	p_material->set_shader_parameter("swell_colour_tex", ImageTexture::create_from_image(grid_image));
	p_material->set_shader_parameter("swell_tex", ImageTexture::create_from_image(swell));
	p_material->set_shader_parameter("n_swell", (int64_t)grid);
}

// Draws the stored edge points (x, y, step, angle; 6 bytes each) into a float image. Every point is a small step profile across its edge (up on the
// uphill side, down on the other), a Gaussian along the edge so that neighbouring points overlap smoothly.
Ref<ImageTexture> LumpBaker::edge_texture() const {
	const int size = 1024;
	const PackedByteArray data = FileAccess::get_file_as_bytes("res://systems/world_gen/boulder_edges.bin");
	std::vector<float> field((size_t)size * size, 0.0f);
	const int64_t count = data.size() / 6;
	const double norm = EDGE_SPACING / (EDGE_TANGENT_SIGMA * std::sqrt(Math_TAU));
	for (int64_t i = 0; i < count; i++) {
		const int64_t base = i * 6;
		const int cx = (int)data.decode_u16(base);
		const int cy = (int)data.decode_u16(base + 2);
		const double amp = (double)data[base + 4] / 255.0 * EDGE_STEP_MAX;
		const double angle = (double)data[base + 5] / 255.0 * Math_TAU;
		const double nx = std::cos(angle);
		const double ny = std::sin(angle);
		for (int dy = -EDGE_RADIUS; dy <= EDGE_RADIUS; dy++) {
			const int y = posmod_i(cy + dy, size); // (the tile wraps: a stamp at the border continues on the other side)
			for (int dx = -EDGE_RADIUS; dx <= EDGE_RADIUS; dx++) {
				const int x = posmod_i(cx + dx, size);
				const double across = dx * nx + dy * ny;
				const double along = -dx * ny + dy * nx;
				const double weight = std::exp(-0.5 * std::pow(along / EDGE_TANGENT_SIGMA, 2.0)) * norm;
				double profile = 0.5 * amp * std::tanh(across / EDGE_RISE);
				profile *= std::exp(-std::pow(across / (double)EDGE_RADIUS, 2.0));
				field[(size_t)y * size + x] += (float)(profile * weight);
			}
		}
	}
	return ImageTexture::create_from_image(float_image(field, size, (int)resolution));
}

// The thin cracks (x, y, strength, width; 6 bytes each, from extract_cracks.py) as an image. Each crack pixel is a small cross so that the lines
// stay continuous at any slope.
Ref<ImageTexture> LumpBaker::crack_texture() const {
	const int size = 1024;
	const PackedByteArray data = FileAccess::get_file_as_bytes("res://systems/world_gen/boulder_cracks.bin");
	std::vector<float> field((size_t)size * size, 0.0f);
	for (int64_t i = 0; i < data.size() / 6; i++) {
		const int64_t base = i * 6;
		const int cx = (int)data.decode_u16(base);
		const int cy = (int)data.decode_u16(base + 2);
		const double strength = (double)data[base + 4] / 255.0;
		for (int dy = -1; dy < 2; dy++) {
			for (int dx = -1; dx < 2; dx++) {
				const int x = posmod_i(cx + dx, size);
				const int y = posmod_i(cy + dy, size);
				double weight = 0.3;
				if (dx == 0 && dy == 0) {
					weight = 1.0;
				} else if (dx == 0 || dy == 0) {
					weight = 0.55;
				}
				float &cell = field[(size_t)y * size + x];
				cell = std::max(cell, (float)(strength * weight));
			}
		}
	}
	return ImageTexture::create_from_image(float_image(field, size, (int)resolution));
}

// The tile of one fitted rock face (`name` is a key of LumpFits.fits()) as an Image (RGBA8).
void LumpBaker::bake_async(const String &p_name, double p_seed, ImageDone p_done) {
	const Dictionary fit = Dictionary(LumpFits::fits())[p_name];
	Dictionary params;
	PackedFloat32Array p = fit["params"];
	const double calm = lookup(CALM, p_name, 1.0);
	p.set(12, (float)(p[12] * calm));
	p.set(14, (float)(p[14] * calm));
	params["p"] = p;
	params["wiggle_cracks"] = lookup(WIGGLE_CRACKS, p_name, 0.0);
	params["bp"] = BoulderParams::as_packed();
	params["res"] = (double)resolution;
	if (p_name == "rock_boulder_dry") {
		// the features go into a throw-away material to reuse their texture set-up, then their parameters are copied across
		Ref<ShaderMaterial> holder;
		holder.instantiate();
		set_features(holder);
		const char *names[] = { "lobe_tex", "speck_tex", "n_lobes", "n_specks", "crack_tex", "edge_tex", "swell_colour_tex", "swell_tex", "n_swell" };
		for (const char *key : names) {
			params[key] = holder->get_shader_parameter(key);
		}
	}
	params["rim_lobes"] = lookup(RIM_LOBES, p_name, 0.0);
	params["tile_cm"] = fit["tile_cm"];
	// the guide and the fine relief lift parts above the fitted range: widen it, no flat clipping
	const Vector2 range_fit = fit["height_range"];
	params["height_range"] = Vector2(range_fit.x - 0.25f * (range_fit.y - range_fit.x), range_fit.y + 0.35f * (range_fit.y - range_fit.x));
	params["ramp"] = colours_of(fit["ramp"]);
	params["seed"] = p_seed;
	params["light_colour"] = vec3_of(fit["light"]);
	params["dark_colour"] = vec3_of(fit["dark"]);
	params["dark_share"] = (double)fit["dark_share"] * lookup(STAIN_AMOUNT, p_name, 0.0);
	params["guide"] = fit["guide"];
	params["guide_mix"] = guide_mix(p_name);
	const uint64_t self_id = get_instance_id();
	BakeJob::render(this, shader_at("lump_bake.gdshader"), params, (int)resolution, (int)resolution, true,
			[self_id, p_name, p_seed, p_done](Ref<Image> p_image) {
				LumpBaker *self = Object::cast_to<LumpBaker>(ObjectDB::get_instance(self_id));
				if (self == nullptr) {
					return;
				}
				auto match = [self, p_name, p_done](Ref<Image> p_next) { ColourMatch::apply(self, p_next, p_name, p_done); };
				if (p_name != "rock_boulder_dry") {
					match(p_image);
					return;
				}
				// the boulder's second pass: colour detail derived from the generated height. Cavities come out darker and convex tops lighter.
				Dictionary pass;
				pass["first_pass"] = ImageTexture::create_from_image(p_image);
				pass["texel"] = 1.0 / (double)p_image->get_width();
				pass["px_scale"] = (double)p_image->get_width() / 1024.0;
				pass["strength"] = BoulderParams::get_value(37);
				pass["chroma"] = BoulderParams::get_value(38);
				pass["clip_level"] = BoulderParams::get_value(42);
				pass["small_scale"] = BoulderParams::get_value(43);
				pass["up_scale"] = BoulderParams::get_value(47);
				BakeJob::render(self, shader_at("lump_colour_pass.gdshader"), pass, p_image->get_width(), p_image->get_height(), true,
						[p_seed, match](Ref<Image> p_second) {
							if (!Math::is_equal_approx(p_seed, 1.0)) {
								p_second = LumpBaker::vary(p_second, p_seed);
							}
							match(p_second);
						});
			});
}

// One of the boulder's other material maps derived from its bake (colour in rgb, height in alpha): 0 normal (OpenGL), 1 ambient occlusion,
// 2 roughness, 3 the packed ARM map. The relations are in lump_maps_pass.gdshader.
void LumpBaker::derive_map_async(const Ref<Image> &p_baked, int p_mode, ImageDone p_done) {
	Dictionary params;
	params["baked"] = ImageTexture::create_from_image(p_baked);
	params["mode"] = (int64_t)p_mode;
	params["texel"] = 1.0 / (double)p_baked->get_width();
	params["tile_px"] = (double)p_baked->get_width();
	params["edge_tex"] = edge_tex;
	params["crack_tex"] = crack_tex;
	params["lobe_tex"] = lobe_tex;
	params["n_lobes"] = lobe_count;
	BakeJob::render(this, shader_at("lump_maps_pass.gdshader"), params, p_baked->get_width(), p_baked->get_height(), false, p_done);
}

// ---------------------------------------------------------------------------------------------------------
// GroundBaker

void GroundBaker::_bind_methods() {
	ClassDB::bind_static_method("GroundBaker", D_METHOD("litter_tile_m"), &GroundBaker::litter_tile_m);
	ClassDB::bind_static_method("GroundBaker", D_METHOD("gravel_tile_m"), &GroundBaker::gravel_tile_m);
	ClassDB::bind_static_method("GroundBaker", D_METHOD("red_tile_m"), &GroundBaker::red_tile_m);
	ClassDB::bind_static_method("GroundBaker", D_METHOD("mean_linear", "map"), &GroundBaker::mean_linear);
	ClassDB::bind_method(D_METHOD("bake_litter"), &GroundBaker::bake_litter);
	ClassDB::bind_method(D_METHOD("bake_gravel"), &GroundBaker::bake_gravel);
	ClassDB::bind_method(D_METHOD("bake_red"), &GroundBaker::bake_red);
	ClassDB::bind_method(D_METHOD("litter_tile"), &GroundBaker::litter_tile);
}

Signal GroundBaker::bake_litter() {
	return BakeTicket::open(this, [this](std::function<void(const Variant &)> p_emit) {
		bake_litter_async([p_emit](Array p_maps) { p_emit(p_maps); });
	});
}
Signal GroundBaker::bake_gravel() {
	return BakeTicket::open(this, [this](std::function<void(const Variant &)> p_emit) {
		bake_gravel_async([p_emit](Array p_maps) { p_emit(p_maps); });
	});
}
Signal GroundBaker::bake_red() {
	return BakeTicket::open(this, [this](std::function<void(const Variant &)> p_emit) {
		bake_red_async([p_emit](Array p_maps) { p_emit(p_maps); });
	});
}
Signal GroundBaker::litter_tile() {
	return BakeTicket::open(this, [this](std::function<void(const Variant &)> p_emit) {
		litter_tile_async([p_emit](Ref<Image> p_image) { p_emit(p_image); });
	});
}

// The baked leaf-litter tile (colour in rgb, height in alpha).
void GroundBaker::litter_tile_async(ImageDone p_done) {
	BarkBaker *baker = memnew(BarkBaker);
	add_child(baker);
	// the bark colour model (cavity gain, mottling) is far too strong for litter: leaves take the photograph's colours one by one and nothing else
	Dictionary fits = LitterFits::fits();
	Dictionary leaves = fits["forest_leaves_03"];
	leaves["gain"] = 0.6;
	leaves["mottle"] = 0.0;
	baker->bake_async("forest_leaves_03", 1.0, fits, [baker, p_done](Ref<Image> p_tile) {
		baker->queue_free();
		p_done(p_tile);
	});
}

void GroundBaker::bake_litter_async(std::function<void(Array)> p_done) {
	const uint64_t self_id = get_instance_id();
	litter_tile_async([self_id, p_done](Ref<Image> p_tile) {
		GroundBaker *self = Object::cast_to<GroundBaker>(ObjectDB::get_instance(self_id));
		if (self != nullptr) {
			self->maps_async(p_tile, p_done);
		}
	});
}

void GroundBaker::bake_gravel_async(std::function<void(Array)> p_done) {
	ChipBaker *chips = memnew(ChipBaker);
	add_child(chips);
	const uint64_t self_id = get_instance_id();
	chips->bake_async("gravel_soil", 1.0, [chips, self_id, p_done](Ref<Image> p_tile) {
		chips->queue_free();
		GroundBaker *self = Object::cast_to<GroundBaker>(ObjectDB::get_instance(self_id));
		if (self != nullptr) {
			self->maps_async(p_tile, p_done);
		}
	});
}

void GroundBaker::bake_red_async(std::function<void(Array)> p_done) {
	SoilBaker *soil = memnew(SoilBaker);
	add_child(soil);
	const uint64_t self_id = get_instance_id();
	soil->bake_async("red_soil", 1.0, [soil, self_id, p_done](Ref<Image> p_tile) {
		soil->queue_free();
		GroundBaker *self = Object::cast_to<GroundBaker>(ObjectDB::get_instance(self_id));
		if (self != nullptr) {
			self->maps_async(p_tile, p_done);
		}
	});
}

void GroundBaker::maps_async(const Ref<Image> &p_tile, std::function<void(Array)> p_done) {
	Ref<ImageTexture> texture = ImageTexture::create_from_image(p_tile);
	const uint64_t self_id = get_instance_id();
	pass_async(texture, 0, [self_id, texture, p_done](Ref<Image> p_colour) {
		GroundBaker *self = Object::cast_to<GroundBaker>(ObjectDB::get_instance(self_id));
		if (self == nullptr) {
			return;
		}
		self->pass_async(texture, 1, [p_colour, p_done](Ref<Image> p_normal) {
			Array maps;
			maps.push_back(p_colour);
			maps.push_back(p_normal);
			p_done(maps);
		});
	});
}

void GroundBaker::pass_async(const Ref<ImageTexture> &p_tile, int p_mode, ImageDone p_done) {
	const Vector2i size = Vector2i(p_tile->get_size());
	Dictionary params;
	params["tile"] = p_tile;
	params["mode"] = (int64_t)p_mode;
	BakeJob::render(this, shader_at("ground_maps.gdshader"), params, size.x, size.y, true, p_done);
}

// The mean colour of a colour map in linear light (the ground shader divides the scan by it).
Vector3 GroundBaker::mean_linear(const Ref<Image> &p_map) {
	Ref<Image> small = p_map->duplicate();
	small->resize(32, 32, Image::INTERPOLATE_LANCZOS);
	Vector3 sum;
	for (int y = 0; y < 32; y++) {
		for (int x = 0; x < 32; x++) {
			const Color colour = small->get_pixel(x, y).srgb_to_linear();
			sum += Vector3(colour.r, colour.g, colour.b);
		}
	}
	return sum / 1024.0f;
}

// ---------------------------------------------------------------------------------------------------------
// PlanetBarkBake

namespace {
// Every switch that opts a procedural surface in (its PLANET_PROCEDURAL_* / PLANET_BARK_* name).
const char *const PROCEDURAL_SWITCHES[] = {
	"PLANET_PROCEDURAL_PINE", "PLANET_PROCEDURAL_ASH", "PLANET_PROCEDURAL_PALM",
	"PLANET_PROCEDURAL_LITTER", "PLANET_PROCEDURAL_GRAVEL", "PLANET_PROCEDURAL_RED",
	"PLANET_PROCEDURAL_WOOD", "PLANET_PROCEDURAL_LUMPS", "PLANET_PROCEDURAL_CELLS",
	"PLANET_BARK_GROOVES"
};

void set_scan(const Ref<ShaderMaterial> &p_ground, const char *p_prefix, const Array &p_maps, double p_tile_m) {
	Ref<Image> colour = p_maps[0];
	Ref<Image> normal = p_maps[1];
	colour->generate_mipmaps();
	normal->generate_mipmaps();
	const String prefix = p_prefix;
	p_ground->set_shader_parameter(StringName(String("scan_") + prefix + "_c"), ImageTexture::create_from_image(colour));
	p_ground->set_shader_parameter(StringName(String("scan_") + prefix + "_n"), ImageTexture::create_from_image(normal));
	p_ground->set_shader_parameter(StringName(String("scan_") + prefix + "_mean"), GroundBaker::mean_linear(colour));
	p_ground->set_shader_parameter(StringName(String("scan_") + prefix + "_size"), p_tile_m);
}
} // namespace

void PlanetBarkBake::_bind_methods() {
	ClassDB::bind_method(D_METHOD("run"), &PlanetBarkBake::run);
}

// One switch for all of them: the environment variable PLANET_PROCEDURAL_ALL, or a file named `procedural_all` in the project folder (from the
// editor: create it, run, delete it).
bool PlanetBarkBake::procedural_all_requested() const {
	return has_env("PLANET_PROCEDURAL_ALL") || FileAccess::file_exists("res://procedural_all");
}

// Runs the bakes, one after the other (each waits for its frames): it returns at once and carries on over the next frames.
void PlanetBarkBake::run() {
	if (procedural_all_requested()) {
		for (const char *name : PROCEDURAL_SWITCHES) {
			OS::get_singleton()->set_environment(name, "1");
		}
		UtilityFunctions::print("PROCEDURAL_ALL: every procedural surface is on");
	}
	if (has_env("PLANET_STOCH_BARK")) { // (a test: AGENT_TASKS/086)
		FloraMeshes::material()->set_shader_parameter("stoch_tiling", true);
	}
	using Next = std::function<void()>;
	using Step = std::function<void(Next)>;
	auto steps = std::make_shared<std::vector<Step>>();
	const uint64_t self_id = get_instance_id();
	auto self_of = [self_id]() { return Object::cast_to<PlanetBarkBake>(ObjectDB::get_instance(self_id)); };

	if (has_env("PLANET_PROCEDURAL_LITTER") && !is_headless()) {
		steps->push_back([self_of](Next next) { // (the forest floor's leaf scan from the fitted generator)
			PlanetBarkBake *self = self_of();
			GroundBaker *litter = memnew(GroundBaker);
			self->add_child(litter);
			litter->bake_litter_async([litter, next](Array maps) {
				set_scan(PlanetTile::ground_material(), "leaf", maps, GroundBaker::litter_tile_m());
				litter->queue_free();
				next();
			});
		});
	}
	if (has_env("PLANET_PROCEDURAL_RED") && !is_headless()) {
		steps->push_back([self_of](Next next) { // (the red soil scan from the fitted soil generator)
			PlanetBarkBake *self = self_of();
			GroundBaker *red = memnew(GroundBaker);
			self->add_child(red);
			red->bake_red_async([red, next](Array maps) {
				set_scan(PlanetTile::ground_material(), "red", maps, GroundBaker::red_tile_m());
				red->queue_free();
				next();
			});
		});
	}
	if (has_env("PLANET_PROCEDURAL_GRAVEL") && !is_headless()) {
		steps->push_back([self_of](Next next) { // (the gravel scan from the fitted chips)
			PlanetBarkBake *self = self_of();
			GroundBaker *gravel = memnew(GroundBaker);
			self->add_child(gravel);
			gravel->bake_gravel_async([gravel, next](Array maps) {
				set_scan(PlanetTile::ground_material(), "gravel", maps, GroundBaker::gravel_tile_m());
				gravel->queue_free();
				next();
			});
		});
	}
	if (has_env("PLANET_PROCEDURAL_WOOD") && !is_headless()) {
		steps->push_back([self_of](Next next) { // (the cabins' boards from the fitted generator)
			PlanetBarkBake *self = self_of();
			WoodBaker *wood = memnew(WoodBaker);
			self->add_child(wood);
			wood->bake_async("oak_wood_planks", 1.0, [wood, next](Ref<Image> tile) {
				tile->generate_mipmaps();
				Ref<ShaderMaterial> boards = FloraMeshes::structure_material();
				boards->set_shader_parameter("wood_tile", ImageTexture::create_from_image(tile));
				boards->set_shader_parameter("wood_tile_on", 1.0);
				boards->set_shader_parameter("wood_tile_m", 1.2);
				wood->queue_free();
				next();
			});
		});
	}
	if (!(has_env("PLANET_PHOTO_BARK") || is_headless())) { // (the photographs for every bark; the procedural oak is the default: AGENT_TASKS/085)
		steps->push_back([self_of](Next next) {
			PlanetBarkBake *self = self_of();
			BarkBaker *baker = memnew(BarkBaker);
			self->add_child(baker);
			baker->make_array_async(false, [baker, next](Ref<Texture2DArray> array) {
				Ref<ShaderMaterial> material = FloraMeshes::material();
				material->set_shader_parameter("bark_photo", array);
				material->set_shader_parameter("tall_slot", 1.0); // (the baked cedar is square)
				if (has_env("PLANET_PROCEDURAL_PALM")) {
					material->set_shader_parameter("tall_palm", 1.0); // (so are the baked rings)
				}
				baker->queue_free();
				next();
			});
		});
		if (has_env("PLANET_PROCEDURAL_ROCKS") || has_env("PLANET_PROCEDURAL_LUMPS") || has_env("PLANET_PROCEDURAL_CELLS")) { // (not good enough yet: AGENT_TASKS/084)
			steps->push_back([self_of](Next next) {
				PlanetBarkBake *self = self_of();
				RockBaker *rocks = memnew(RockBaker);
				self->add_child(rocks);
				rocks->make_array_async([rocks, next](Ref<Texture2DArray> array) {
					FloraMeshes::material()->set_shader_parameter("rock_photo", array);
					rocks->queue_free();
					next();
				});
			});
		}
	}
	auto go = std::make_shared<std::function<void(size_t)>>();
	*go = [steps, go, self_id](size_t i) {
		if (i >= steps->size() || ObjectDB::get_instance(self_id) == nullptr) {
			return;
		}
		std::function<void(size_t)> again = *go;
		(*steps)[i]([again, i]() { again(i + 1); });
	};
	(*go)(0);
}
