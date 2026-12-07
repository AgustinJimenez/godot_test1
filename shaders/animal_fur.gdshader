shader_type spatial;
render_mode cull_back, diffuse_burley, specular_schlick_ggx;
// Fur for the generated animals (tools/blender/make_animals.py): the coat colours painted per vertex (COLOR) get a strand pattern laid in the mesh's own space
// (the animals have no UVs), a strand-height bump taken from derivatives, a banded guard-hair brightness and a soft rim of backlit hair.
// NOTE: no self-shadowed parallax yet (it needs a tangent frame, so UVs on the animals): see AGENT_TASKS/107_enemies.md.

uniform float strand_density = 380.0;      // strands per metre across the body
uniform float strand_stretch = 0.12;       // strands run along the body: noise is stretched this much along the animal's length
uniform float bump_strength : hint_range(0.0, 2.0) = 0.7;
uniform float colour_variation : hint_range(0.0, 0.6) = 0.22;
uniform float band_strength : hint_range(0.0, 1.0) = 0.35;   // lighter tips / darker roots of the guard hairs
uniform float rim_strength : hint_range(0.0, 1.0) = 0.28;
uniform float roughness_value : hint_range(0.0, 1.0) = 0.9;

varying vec3 local_pos;

float hash(vec3 p) {
	p = fract(p * vec3(0.1031, 0.1030, 0.0973));
	p += dot(p, p.yxz + 33.33);
	return fract((p.x + p.y) * p.z);
}

float value_noise3(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float a = mix(mix(hash(i), hash(i + vec3(1, 0, 0)), f.x), mix(hash(i + vec3(0, 1, 0)), hash(i + vec3(1, 1, 0)), f.x), f.y);
	float b = mix(mix(hash(i + vec3(0, 0, 1)), hash(i + vec3(1, 0, 1)), f.x), mix(hash(i + vec3(0, 1, 1)), hash(i + vec3(1, 1, 1)), f.x), f.y);
	return mix(a, b, f.z);
}

float strands(vec3 p) {
	vec3 q = vec3(p.x, p.y, p.z * strand_stretch) * strand_density;   // z is the animal's length axis in the mesh: strands are long that way
	return value_noise3(q) * 0.65 + value_noise3(q * 2.3 + 17.0) * 0.35;
}

void vertex() {
	local_pos = VERTEX;
}

void fragment() {
	float h = strands(local_pos);
	float coarse = value_noise3(local_pos * 7.0);                  // patches of lighter and darker coat
	vec3 base = COLOR.rgb;
	base *= 1.0 - colour_variation + colour_variation * 2.0 * coarse;
	base *= 1.0 - band_strength + band_strength * 2.0 * h;           // guard hairs: light tips, dark roots
	// bump from the strand height (screen-space derivatives: no UVs needed)
	float footprint = length(fwidth(local_pos)) * strand_density;
	float fade = 1.0 - smoothstep(0.6, 2.2, footprint);              // strands finer than a pixel would only shimmer
	vec3 grad = vec3(dFdx(h), dFdy(h), 0.0);
	NORMAL = normalize(NORMAL - vec3(grad.xy, 0.0) * bump_strength * 3.0 * fade);
	ALBEDO = base;
	ROUGHNESS = roughness_value - 0.1 * (h - 0.5);
	SPECULAR = 0.3;
	RIM = rim_strength;
	RIM_TINT = 0.6;
}
