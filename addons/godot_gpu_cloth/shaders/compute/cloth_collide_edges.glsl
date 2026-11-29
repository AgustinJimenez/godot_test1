#[compute]
#version 450

// LOCAL PATCH (godot_test1): cloth EDGES against capsule colliders. The particle pass cannot see an edge that runs through a collider while both its end
// particles are outside it (a rod pushed through a sheet). One thread per distance constraint (dispatched per constraint group, so no two threads share a
// particle): find the closest points of the edge and the capsule's axis, take the side the edge was on at the substep start (positions[]) and, if the edge is
// now inside the capsule's radius, push it out along that side, shared between its two particles by where on the edge the contact is.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

layout(set = 0, binding = 0, std430) restrict readonly buffer Positions   { vec4 positions[];   };
layout(set = 0, binding = 1, std430) restrict buffer Predicted            { vec4 predicted[];   };
layout(set = 0, binding = 3, std430) restrict readonly buffer Constraints { vec4 constraints[]; };
layout(set = 0, binding = 4, std430) restrict readonly buffer Colliders   { vec4 colliders[];   };
layout(set = 0, binding = 6, std430) restrict readonly buffer CollidersPrev { vec4 colliders_prev[]; };

layout(push_constant, std430) uniform Params {
    uint constraint_offset;
    uint constraint_count;
    uint collider_count;
    float collider_blend;
    float blend_step;   // 1 / substeps: the collider's pose when the substep began is at collider_blend - blend_step
    float pad5, pad6, pad7;
};

// closest points of segments p1-q1 and p2-q2 (Ericson, Real-Time Collision Detection 5.1.9): s along the first, t along the second
void closest_segments(vec3 p1, vec3 q1, vec3 p2, vec3 q2, out float s, out float t) {
    vec3 d1 = q1 - p1;
    vec3 d2 = q2 - p2;
    vec3 r = p1 - p2;
    float a = dot(d1, d1);
    float e = dot(d2, d2);
    float f = dot(d2, r);
    s = 0.0;
    t = 0.0;
    if (a <= 1e-12 && e <= 1e-12) return;
    if (a <= 1e-12) {
        t = clamp(f / e, 0.0, 1.0);
        return;
    }
    float c = dot(d1, r);
    if (e <= 1e-12) {
        s = clamp(-c / a, 0.0, 1.0);
        return;
    }
    float b = dot(d1, d2);
    float denom = a * e - b * b;
    s = (denom > 1e-12) ? clamp((b * f - c * e) / denom, 0.0, 1.0) : 0.0;
    t = (b * s + f) / e;
    if (t < 0.0) {
        t = 0.0;
        s = clamp(-c / a, 0.0, 1.0);
    } else if (t > 1.0) {
        t = 1.0;
        s = clamp((b - c) / a, 0.0, 1.0);
    }
}

void main() {
    uint idx = gl_GlobalInvocationID.x;
    if (idx >= constraint_count) return;
    uint cidx = constraint_offset + idx;

    uint a = uint(constraints[cidx].x);
    uint b = uint(constraints[cidx].y);
    float wa = predicted[a].w;
    float wb = predicted[b].w;
    if (wa + wb < 1e-7) return;

    vec3 pa = predicted[a].xyz;
    vec3 pb = predicted[b].xyz;
    vec3 sa = positions[a].xyz;
    vec3 sb = positions[b].xyz;

    for (uint c = 0; c < collider_count; c++) {
        if (colliders[c * 4 + 1].w > 0.5) continue;   // capsules and spheres only
        vec4  c0 = colliders[c * 4];
        vec4  c1 = colliders[c * 4 + 1];
        if (collider_blend < 0.9999) {
            c0 = mix(colliders_prev[c * 4], c0, collider_blend);
            c1 = mix(colliders_prev[c * 4 + 1], c1, collider_blend);
        }
        vec3  ca = c0.xyz;
        vec3  cb = c1.xyz;
        float r  = c0.w;
        vec3  ca_s = ca;
        vec3  cb_s = cb;
        if (collider_blend < 0.9999) {
            float blend_start = max(collider_blend - blend_step, 0.0);
            ca_s = mix(colliders_prev[c * 4].xyz, colliders[c * 4].xyz, blend_start);
            cb_s = mix(colliders_prev[c * 4 + 1].xyz, colliders[c * 4 + 1].xyz, blend_start);
        }

        // the side the edge was on when the substep began
        float s0, t0;
        closest_segments(sa, sb, ca_s, cb_s, s0, t0);
        vec3 e0 = mix(sa, sb, s0);
        vec3 q0 = mix(ca_s, cb_s, t0);
        vec3 n0 = e0 - q0;
        float l0 = length(n0);
        if (l0 < 1e-6) continue;   // already through: no side to go back to
        n0 /= l0;

        // where it is now
        float s1, t1;
        closest_segments(pa, pb, ca, cb, s1, t1);
        vec3 e1 = mix(pa, pb, s1);
        vec3 q1 = mix(ca, cb, t1);
        if (distance(e1, q1) >= r) continue;
        float height = dot(e1 - q1, n0);   // how far out along the old side
        if (height >= r) continue;

        vec3  push  = n0 * (r - height);
        float denom = (1.0 - s1) * (1.0 - s1) * wa + s1 * s1 * wb;
        if (denom < 1e-9) continue;
        pa += push * ((1.0 - s1) * wa / denom);
        pb += push * (s1 * wb / denom);
    }

    predicted[a] = vec4(pa, wa);
    predicted[b] = vec4(pb, wb);
}
