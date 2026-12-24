#pragma once

// Sky3D's scattering and angle helpers. Copyright (c) 2023-2025 Cory Petkovsek and Contributors, (c) 2021 J. Cuellar; license in addons/sky_3d.
// After Preetham and Hoffman: https://developer.amd.com/wordpress/media/2012/10/ATI-LightScattering.pdf

#include <godot_cpp/variant/vector3.hpp>

#include <cmath>

namespace sky3d_scatter {

using godot::real_t;
using godot::Vector3;

constexpr double kPi = 3.14159265358979323846;
constexpr double kTau = 2.0 * kPi;

inline Vector3 compute_wavelenghts_lambda(const Vector3 &p_value) {
	return p_value * (real_t)1e-9;
}

inline Vector3 compute_wavelenghts(const Vector3 &p_lambda) {
	return Vector3((real_t)std::pow((double)p_lambda.x, 4.0), (real_t)std::pow((double)p_lambda.y, 4.0), (real_t)std::pow((double)p_lambda.z, 4.0));
}

inline Vector3 compute_beta_ray(const Vector3 &p_wavelenghts) {
	const double n2 = 1.00060009; // index of the air's refraction, squared
	const double molecules = 2.545e25; // molecular density
	const double pn = 0.035; // depolarization of standard air
	const double kr = 8.0 * std::pow(kPi, 3.0) * std::pow(n2 - 1.0, 2.0) * (6.0 + 3.0 * pn);
	const Vector3 ret = p_wavelenghts * (real_t)(3.0 * molecules) * (real_t)(6.0 - 7.0 * pn);
	return Vector3((real_t)(kr / ret.x), (real_t)(kr / ret.y), (real_t)(kr / ret.z));
}

inline Vector3 compute_beta_mie(double p_mie, double p_turbidity) {
	return Vector3(1, 1, 1) * (real_t)p_mie * (real_t)p_turbidity * (real_t)434e-6;
}

inline Vector3 get_partial_mie_phase(double p_g) {
	const double g2 = p_g * p_g;
	return Vector3((real_t)(1.0 - g2), (real_t)(1.0 + g2), (real_t)(2.0 * p_g));
}

inline Vector3 spherical_to_cartesian(double p_theta, double p_azimuth) {
	const double sin_theta = std::sin(p_theta);
	return Vector3((real_t)(sin_theta * std::sin(p_azimuth)), (real_t)std::cos(p_theta), (real_t)(sin_theta * std::cos(p_azimuth)));
}

} // namespace sky3d_scatter
