#include "bakers_native_internal.h"

namespace {

bool is_headless() {
	return DisplayServer::get_singleton()->get_name() == "headless";
}
const std::map<std::string, double> STAIN_AMOUNT = { { "rock_06", 1.0 } }; // how much of the photograph's staining each rock shows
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
