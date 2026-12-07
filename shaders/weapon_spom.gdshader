shader_type spatial;
// Weapon surfaces with SPOM (self-shadowed parallax occlusion mapping), in the mesh's own space (the Blender weapons have no UVs): the grain of
// wood, the brushing of steel, the stipple of polymer, the pores of leather, the peening of brass all have real depth (the view ray is marched
// through a height field, the hit point's colour and normal are used) and cast their own shadows toward the sun. Materials: materials/weapons/*.tres.
render_mode diffuse_burley, specular_schlick_ggx;

uniform int kind = 0;                       // 0 wood, 1 brushed steel, 2 polymer stipple, 3 leather pores, 4 peened brass
uniform vec3 albedo_color : source_color = vec3(0.4, 0.25, 0.12);
uniform vec3 deep_color : source_color = vec3(0.2, 0.12, 0.06);   // the bottom of the grooves
uniform float metallic_amount : hint_range(0.0, 1.0) = 0.0;
uniform float roughness_base : hint_range(0.0, 1.0) = 0.6;
uniform float specular_amount : hint_range(0.0, 1.0) = 0.5;   // the dielectric reflection (matte polymer: low)
uniform float detail_scale = 400.0;         // the pattern's cells per metre
uniform float relief_depth = 0.0007;        // the layer's depth (m)
uniform float normal_strength = 1.0;
uniform vec3 sun_dir_world = vec3(0.35, 0.8, 0.45);   // toward the main light (labs and levels may set it)
uniform float pom_near = 0.3;               // the depth fades in below this many pattern cells per pixel
uniform int pom_steps : hint_range(4, 48) = 14;
uniform int pom_shadow_steps : hint_range(2, 24) = 6;
uniform float shadow_strength = 0.6;

varying vec3 local_pos;
varying vec3 local_normal;
varying vec3 local_cam;
varying vec3 local_sun;

float hash31(vec3 p) {
	p = fract(p * 0.1031);
	p += dot(p, p.zyx + 31.32);
	return fract((p.x + p.y) * p.z);
}

float vnoise(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float a = mix(mix(hash31(i), hash31(i + vec3(1, 0, 0)), f.x), mix(hash31(i + vec3(0, 1, 0)), hash31(i + vec3(1, 1, 0)), f.x), f.y);
	float b = mix(mix(hash31(i + vec3(0, 0, 1)), hash31(i + vec3(1, 0, 1)), f.x), mix(hash31(i + vec3(0, 1, 1)), hash31(i + vec3(1, 1, 1)), f.x), f.y);
	return mix(a, b, f.z);
}

// Height of the surface at a mesh-space point: 1 the top, 0 the bottom of the grooves.
float height_at(vec3 p) {
	vec3 q = p * detail_scale;
	if (kind == 0) { // wood: growth rings round the long axis (Y), stretched along it, with fibres
		float r = length(q.xz) * 0.02 + vnoise(vec3(q.xz * 0.05, q.y * 0.004)) * 1.5;
		float ring = abs(fract(r * 6.0) - 0.5) * 2.0;
		float fibre = vnoise(vec3(q.x * 1.2, q.y * 0.06, q.z * 1.2));
		return clamp(ring * 0.55 + fibre * 0.45, 0.0, 1.0);
	} else if (kind == 1) { // brushed steel: fine scratches along the long axis (the mesh's Z) and machining marks
		float s = vnoise(vec3(q.x * 2.0, q.y * 2.0, q.z * 0.05)) * 0.6 + vnoise(vec3(q.x * 5.0, q.y * 5.0, q.z * 0.12)) * 0.4;
		return smoothstep(0.2, 0.8, s);
	} else if (kind == 2) { // polymer: pebbled stipple
		float n = vnoise(q * 0.5);
		return smoothstep(0.35, 0.75, n) * 0.8 + vnoise(q * 1.7) * 0.2;
	} else if (kind == 3) { // leather: pores and creases
		float a = vnoise(q * 0.45);
		float b = vnoise(q * 1.3);
		return clamp(1.0 - smoothstep(0.0, 0.18, abs(a - 0.5)) * 0.0 - (1.0 - smoothstep(0.0, 0.14, abs(a - 0.5))) * 0.8 - (1.0 - b) * 0.15, 0.0, 1.0);
	}
	// peened brass: small hammer dimples
	float n = vnoise(q * 0.4);
	return 1.0 - smoothstep(0.3, 0.8, 1.0 - n) * 0.7 - vnoise(q * 1.5) * 0.15;
}

void vertex() {
	local_pos = VERTEX;
	local_normal = NORMAL;
	local_cam = (inverse(MODEL_MATRIX) * vec4(CAMERA_POSITION_WORLD, 1.0)).xyz;
	local_sun = normalize((inverse(MODEL_MATRIX) * vec4(sun_dir_world, 0.0)).xyz);
}

void fragment() {
	vec3 n = normalize(local_normal);
	vec3 view = normalize(local_pos - local_cam);        // travelling into the surface
	float cos_in = max(dot(-view, n), 0.12);
	// the depth fades in with the pattern's size on the screen (far away it is just a colour: no shimmering)
	float cells_per_pixel = length(fwidth(local_pos)) * detail_scale;
	float depth_fade = 1.0 - smoothstep(pom_near, pom_near * 2.0, cells_per_pixel);
	float layer = relief_depth * depth_fade;
	vec3 hit = local_pos;
	float h = height_at(local_pos);
	float shade = 1.0;
	if (layer > 0.00001) {
		float step_len = layer / cos_in / float(pom_steps);
		float depth_prev = 0.0;
		float gap_prev = 0.0;
		float t_hit = 0.0;
		bool found = false;
		for (int i = 1; i <= pom_steps; i++) {
			float t = step_len * float(i);
			vec3 p = local_pos + view * t;
			float surf_depth = (1.0 - height_at(p)) * layer;
			float ray_depth = t * cos_in;
			float gap = ray_depth - surf_depth;
			if (gap >= 0.0) {
				float k = gap_prev / max(gap_prev - gap, 0.000001);   // linear refinement between the last two steps
				t_hit = mix(step_len * float(i - 1), t, clamp(k, 0.0, 1.0));
				found = true;
				break;
			}
			gap_prev = gap;
		}
		if (!found) t_hit = step_len * float(pom_steps);
		hit = local_pos + view * t_hit;
		h = height_at(hit);
		// self-shadow: toward the sun from the hit point, does the height field rise above the ray?
		float sun_up = max(dot(local_sun, n), 0.05);
		float hit_depth = t_hit * cos_in;
		float occluded = 0.0;
		float sun_step = layer / sun_up / float(pom_shadow_steps);
		for (int j = 1; j <= pom_shadow_steps; j++) {
			float s = sun_step * float(j);
			vec3 p = hit + local_sun * s;
			float ray_depth = hit_depth - s * sun_up;
			float surf_depth = (1.0 - height_at(p)) * layer;
			occluded = max(occluded, clamp((ray_depth - surf_depth) / max(layer * 0.15, 0.000001), 0.0, 1.0) * (1.0 - float(j) / float(pom_shadow_steps + 1)));
		}
		shade = 1.0 - occluded * shadow_strength * depth_fade;
		// grooves are darker (ambient occlusion in the layer)
		shade *= mix(0.65, 1.0, mix(1.0, h, depth_fade));
	}
	// the normal from the height gradient at the hit point
	float e = 1.0 / detail_scale * 0.35;
	float hx = height_at(hit + vec3(e, 0.0, 0.0)) - height_at(hit - vec3(e, 0.0, 0.0));
	float hy = height_at(hit + vec3(0.0, e, 0.0)) - height_at(hit - vec3(0.0, e, 0.0));
	float hz = height_at(hit + vec3(0.0, 0.0, e)) - height_at(hit - vec3(0.0, 0.0, e));
	vec3 grad = vec3(hx, hy, hz);
	grad -= n * dot(grad, n);                               // only the part along the surface
	vec3 bumped_local = normalize(n - grad * normal_strength * (0.5 + 1.5 * depth_fade));
	NORMAL = normalize((VIEW_MATRIX * MODEL_MATRIX * vec4(bumped_local, 0.0)).xyz);
	ALBEDO = mix(deep_color, albedo_color, clamp(h, 0.0, 1.0)) * shade;
	METALLIC = metallic_amount;
	ROUGHNESS = clamp(roughness_base + (1.0 - h) * 0.15, 0.04, 1.0);
	SPECULAR = specular_amount;
}
