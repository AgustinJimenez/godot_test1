#include "bakers_native_internal.h"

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
std::vector<float> boulder_values;
bool boulder_values_set = false;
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
struct ArrayRun {
	TypedArray<Image> layers;
	Ref<Image> atlas;
	String atlas_path;
	std::map<int, Ref<Image>> plate_images;
	std::map<int, String> baked; // slot -> fit name
	Dictionary fits;
	std::function<void(int)> step;
};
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
