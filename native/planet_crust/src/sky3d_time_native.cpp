// Sky3D, an atmospheric day and night cycle, in C++. Ported from the GDScript of the Sky3D 2.1 add-on; its shaders, textures and license are in addons/sky_3d.
// Copyright (c) 2023-2025 Cory Petkovsek and Contributors
// Copyright (c) 2021 J. Cuellar

// TimeOfDay: the clock, the date and the orbits (https://stjarnhimlen.se/comp/ppcomp.html).

#include "sky3d_native.h"
#include "sky3d_scatter.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;
using sky3d_scatter::kPi;
using sky3d_scatter::kTau;

namespace {

constexpr double HOURS_PER_DAY = 24.0;
constexpr double RADIANS_PER_HOUR = kPi / 12.0;
constexpr double HALF_PI = kPi / 2.0;

int64_t ticks() {
	return (int64_t)Time::get_singleton()->get_ticks_msec();
}

// degrees into 0..360
double rev(double p_degrees) {
	return p_degrees - (double)(int64_t)std::floor(p_degrees / 360.0) * 360.0;
}

int64_t minutes_of(double p_hours) {
	return (int64_t)std::floor(std::fmod(p_hours, 1.0) * 60.0);
}

// From equatorial coordinates (right ascension and declination, or their hour angle) to the azimuth and the altitude over the observer's horizon.
struct Horizontal {
	double x, y, z;
	Horizontal(double p_hour_angle, double p_declination, double p_latitude) {
		const double cos_decl = std::cos(p_declination);
		const double south = std::cos(p_hour_angle) * cos_decl; // to the celestial equator in the south
		const double west = std::sin(p_hour_angle) * cos_decl;
		const double pole = std::sin(p_declination); // to the north celestial pole
		x = south * std::sin(p_latitude) - pole * std::cos(p_latitude);
		y = west;
		z = south * std::cos(p_latitude) + pole * std::sin(p_latitude);
	}
};

} // namespace

#define TOD_BIND(m_name, ...)                                                           \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &TimeOfDay::set_##m_name); \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &TimeOfDay::get_##m_name);          \
	ADD_PROPERTY(PropertyInfo(__VA_ARGS__), "set_" #m_name, "get_" #m_name)

void TimeOfDay::_bind_methods() {
	ADD_SIGNAL(MethodInfo("time_changed", PropertyInfo(Variant::FLOAT, "value")));
	for (const char *name : { "minute_changed", "hour_changed", "day_changed", "month_changed", "year_changed" }) {
		ADD_SIGNAL(MethodInfo(name, PropertyInfo(Variant::INT, "value")));
	}
	ClassDB::bind_method(D_METHOD("pause"), &TimeOfDay::pause);
	ClassDB::bind_method(D_METHOD("resume"), &TimeOfDay::resume);
	ClassDB::bind_method(D_METHOD("is_leap_year"), &TimeOfDay::is_leap_year);
	ClassDB::bind_method(D_METHOD("max_days_per_month"), &TimeOfDay::max_days_per_month);
	ClassDB::bind_method(D_METHOD("set_time", "hour", "minute", "second"), &TimeOfDay::set_time);
	ClassDB::bind_method(D_METHOD("set_from_datetime_dict", "datetime_dict"), &TimeOfDay::set_from_datetime_dict);
	ClassDB::bind_method(D_METHOD("get_datetime_dict"), &TimeOfDay::get_datetime_dict);
	ClassDB::bind_method(D_METHOD("set_from_unix_timestamp", "timestamp"), &TimeOfDay::set_from_unix_timestamp);
	ClassDB::bind_method(D_METHOD("get_unix_timestamp"), &TimeOfDay::get_unix_timestamp);
	ClassDB::bind_method(D_METHOD("get_current_time_utc0"), &TimeOfDay::get_current_time_utc0);
	ClassDB::bind_method(D_METHOD("get_game_date"), &TimeOfDay::get_game_date);
	ClassDB::bind_method(D_METHOD("get_game_time"), &TimeOfDay::get_game_time);

	const int64_t shown = PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_READ_ONLY;
	ADD_GROUP("General", "");
	TOD_BIND(editor_time_enabled, Variant::BOOL, "editor_time_enabled");
	TOD_BIND(game_time_enabled, Variant::BOOL, "game_time_enabled");
	TOD_BIND(dome_path, Variant::NODE_PATH, "dome_path");
	TOD_BIND(minutes_per_day, Variant::FLOAT, "minutes_per_day");
	TOD_BIND(update_interval, Variant::FLOAT, "update_interval", PROPERTY_HINT_RANGE, "0.016,10,0.001");
	ADD_GROUP("Current Time", "");
	TOD_BIND(system_sync, Variant::BOOL, "system_sync");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "game_date", PROPERTY_HINT_NONE, "", shown), "", "get_game_date");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "game_time", PROPERTY_HINT_NONE, "", shown), "", "get_game_time");
	TOD_BIND(current_time, Variant::FLOAT, "current_time", PROPERTY_HINT_RANGE, "0.0,23.9998,0.0001");
	TOD_BIND(day, Variant::INT, "day", PROPERTY_HINT_RANGE, "0,31");
	TOD_BIND(month, Variant::INT, "month", PROPERTY_HINT_RANGE, "0,12");
	TOD_BIND(year, Variant::INT, "year", PROPERTY_HINT_RANGE, "-9999,9999");
	ADD_GROUP("Planetary And Location", "");
	TOD_BIND(celestials_calculations, Variant::INT, "celestials_calculations", PROPERTY_HINT_ENUM, "Simple,Realistic");
	TOD_BIND(latitude, Variant::FLOAT, "latitude", PROPERTY_HINT_RANGE, "-90,90,0.00001,radians_as_degrees");
	TOD_BIND(longitude, Variant::FLOAT, "longitude", PROPERTY_HINT_RANGE, "-180,180,0.00001,radians_as_degrees");
	TOD_BIND(utc, Variant::FLOAT, "utc", PROPERTY_HINT_RANGE, "-12,14,0.25");
	TOD_BIND(compute_moon_coords, Variant::BOOL, "compute_moon_coords");
	TOD_BIND(compute_deep_space_coords, Variant::BOOL, "compute_deep_space_coords");
	TOD_BIND(moon_coords_offset, Variant::VECTOR2, "moon_coords_offset");
}

Timer *TimeOfDay::update_timer() const {
	return Object::cast_to<Timer>(ObjectDB::get_instance(update_timer_id));
}

SkyDome *TimeOfDay::sky_dome() const {
	return Object::cast_to<SkyDome>(ObjectDB::get_instance(sky_dome_id));
}

void TimeOfDay::_ready() {
	set_dome_path(NodePath(dome_path)); // (a copy: a NodePath assigned to itself comes out empty)
	previous_minute = minutes_of(current_time);
	previous_hour = (int64_t)std::floor(current_time);
	Timer *timer = memnew(Timer);
	timer->set_name("Timer");
	add_child(timer);
	update_timer_id = timer->get_instance_id();
	timer->connect("timeout", callable_mp(this, &TimeOfDay::on_timeout));
	timer->set_wait_time(update_interval);
	resume();
}

void TimeOfDay::on_timeout() {
	if (system_sync) {
		update_time_from_os();
	} else {
		progress_time(0.001 * (double)(ticks() - last_update));
	}
	update_celestial_coords();
	last_update = ticks();
}

void TimeOfDay::pause() {
	if (Timer *timer = update_timer()) {
		timer->stop();
	}
}

void TimeOfDay::resume() {
	Timer *timer = update_timer();
	if (timer == nullptr) {
		return;
	}
	last_update = (int64_t)((double)ticks() - update_interval); // as if after a pause: the timer gets one tick only
	if (Engine::get_singleton()->is_editor_hint() ? editor_time_enabled : game_time_enabled) {
		timer->start();
	}
}

void TimeOfDay::set_editor_time_enabled(bool p_value) {
	editor_time_enabled = p_value;
	if (Engine::get_singleton()->is_editor_hint()) {
		p_value ? resume() : pause();
	}
}

void TimeOfDay::set_game_time_enabled(bool p_value) {
	game_time_enabled = p_value;
	if (!Engine::get_singleton()->is_editor_hint()) {
		p_value ? resume() : pause();
	}
}

void TimeOfDay::set_dome_path(const NodePath &p_value) {
	dome_path = p_value;
	if (!dome_path.is_empty()) {
		if (dome_path == NodePath("../Skydome")) { // (its name before Sky3D 2.1)
			dome_path = NodePath("../SkyDome");
		}
		SkyDome *dome = Object::cast_to<SkyDome>(get_node_or_null(dome_path));
		sky_dome_id = dome != nullptr ? dome->get_instance_id() : 0;
	}
	update_celestial_coords();
}

void TimeOfDay::set_update_interval(double p_value) {
	update_interval = CLAMP(p_value, 0.016, 10.0);
	if (Timer *timer = update_timer()) {
		timer->set_wait_time(update_interval);
	}
	resume();
}

// ---- the date and the time -------------------------------------------------------------------------------------------------------------------------------------

String TimeOfDay::get_game_date() const {
	return vformat("%04d-%02d-%02d", year, month, day);
}

String TimeOfDay::get_game_time() const {
	return vformat("%02d:%02d:%02d", (int64_t)std::floor(current_time), minutes_of(current_time), minutes_of(current_time * 60.0));
}

void TimeOfDay::set_current_time(double p_value) {
	if (current_time == p_value) {
		return;
	}
	current_time = p_value;
	while (current_time > 23.9999) {
		current_time -= 24.0;
		set_day(day + 1);
	}
	while (current_time < 0.0) {
		current_time += 24.0;
		set_day(day - 1);
	}
	emit_signal("time_changed", current_time);
	const int64_t hour = (int64_t)std::floor(current_time);
	const int64_t minute = minutes_of(current_time);
	if (hour != previous_hour) {
		previous_hour = hour;
		emit_signal("hour_changed", hour);
	}
	if (minute != previous_minute) {
		previous_minute = minute;
		emit_signal("minute_changed", minute);
	}
	update_celestial_coords();
}

void TimeOfDay::set_day(int64_t p_value) {
	if (day == p_value) {
		return;
	}
	day = p_value;
	while (day > max_days_per_month()) {
		day -= max_days_per_month();
		set_month(month + 1);
	}
	while (day < 1) {
		set_month(month - 1);
		day += max_days_per_month();
	}
	emit_signal("day_changed", day);
	update_celestial_coords();
}

void TimeOfDay::set_month(int64_t p_value) {
	if (month == p_value) {
		return;
	}
	month = p_value;
	while (month > 12) {
		month -= 12;
		set_year(year + 1);
	}
	while (month < 1) {
		month += 12;
		set_year(year - 1);
	}
	emit_signal("month_changed", month);
	update_celestial_coords();
}

void TimeOfDay::set_year(int64_t p_value) {
	if (year == p_value) {
		return;
	}
	year = p_value;
	emit_signal("year_changed", year);
	update_celestial_coords();
}

bool TimeOfDay::is_leap_year() const {
	return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

int64_t TimeOfDay::max_days_per_month() const {
	switch (month) {
		case 1:
		case 3:
		case 5:
		case 7:
		case 8:
		case 10:
		case 12:
			return 31;
		case 2:
			return is_leap_year() ? 29 : 28;
		default:
			return 30;
	}
}

void TimeOfDay::set_time(int64_t p_hour, int64_t p_minute, int64_t p_second) {
	set_current_time((double)p_hour + (double)p_minute / 60.0 + (double)p_second / 3600.0);
}

void TimeOfDay::set_from_datetime_dict(const Dictionary &p_datetime) {
	set_year(p_datetime["year"]);
	set_month(p_datetime["month"]);
	set_day(p_datetime["day"]);
	set_time(p_datetime["hour"], p_datetime["minute"], p_datetime["second"]);
}

Dictionary TimeOfDay::get_datetime_dict() const {
	Dictionary out;
	out["year"] = year;
	out["month"] = month;
	out["day"] = day;
	out["hour"] = std::floor(current_time);
	out["minute"] = (double)minutes_of(current_time);
	out["second"] = (double)minutes_of(current_time * 60.0);
	return out;
}

void TimeOfDay::set_from_unix_timestamp(int64_t p_timestamp) {
	set_from_datetime_dict(Time::get_singleton()->get_datetime_dict_from_unix_time(p_timestamp));
}

int64_t TimeOfDay::get_unix_timestamp() const {
	return Time::get_singleton()->get_unix_time_from_datetime_dict(get_datetime_dict());
}

void TimeOfDay::progress_time(double p_delta) {
	const double hours_per_second = Math::is_zero_approx(minutes_per_day) ? 0.0 : HOURS_PER_DAY / (minutes_per_day * 60.0);
	set_current_time(current_time + p_delta * hours_per_second);
}

void TimeOfDay::update_time_from_os() {
	const Dictionary now = Time::get_singleton()->get_datetime_dict_from_system();
	set_time(now["hour"], now["minute"], now["second"]);
	set_day(now["day"]);
	set_month(now["month"]);
	set_year(now["year"]);
}

// ---- the sun and the moon --------------------------------------------------------------------------------------------------------------------------------------

void TimeOfDay::set_celestials_calculations(int64_t p_value) {
	celestials_calculations = p_value;
	update_celestial_coords();
	notify_property_list_changed();
}

void TimeOfDay::set_latitude(double p_value) {
	latitude = p_value;
	update_celestial_coords();
}

void TimeOfDay::set_longitude(double p_value) {
	longitude = p_value;
	update_celestial_coords();
}

void TimeOfDay::set_utc(double p_value) {
	utc = p_value;
	update_celestial_coords();
}

void TimeOfDay::set_compute_moon_coords(bool p_value) {
	compute_moon_coords = p_value;
	update_celestial_coords();
	notify_property_list_changed();
}

void TimeOfDay::set_compute_deep_space_coords(bool p_value) {
	compute_deep_space_coords = p_value;
	update_celestial_coords();
}

void TimeOfDay::set_moon_coords_offset(const Vector2 &p_value) {
	moon_coords_offset = p_value;
	update_celestial_coords();
}

// Days since 2000 January 0.0. Every division but the last is an integer one.
double TimeOfDay::get_time_scale() const {
	const int64_t leap_term = 7 * (year + (month + 9) / 12) / 4;
	const int64_t century_term = 3 * ((year + (month - 9) / 7) / 100 + 1) / 4;
	const int64_t month_term = 275 * month / 9;
	return (double)(367 * year - leap_term - century_term + month_term + day - 730515) + current_time / 24.0;
}

// The tilt of the Earth's axis.
double TimeOfDay::get_oblecl() const {
	return Math::deg_to_rad(23.4393 - 3.563e-7 * get_time_scale());
}

void TimeOfDay::update_celestial_coords() {
	SkyDome *dome = sky_dome();
	if (dome == nullptr) {
		return;
	}
	const bool stars = compute_deep_space_coords && dome->get_is_scene_built();
	if (celestials_calculations == SIMPLE) {
		compute_simple_sun_coords();
		dome->set_sun_altitude(sun_coords.y);
		dome->set_sun_azimuth(sun_coords.x);
		if (compute_moon_coords) {
			compute_simple_moon_coords();
			dome->set_moon_altitude(moon_coords.y);
			dome->set_moon_azimuth(moon_coords.x);
		}
		dome->set_celestial_north_pole(Vector3(0, (real_t)std::sin(latitude), (real_t)std::cos(latitude))); // (+Z is north)
		if (stars) {
			dome->get_sky_material()->set_shader_parameter("star_tilt", HALF_PI - latitude);
		}
	} else if (celestials_calculations == REALISTIC) {
		compute_realistic_sun_coords();
		dome->set_sun_altitude(-sun_coords.y);
		dome->set_sun_azimuth(-sun_coords.x);
		if (compute_moon_coords) {
			compute_realistic_moon_coords();
			dome->set_moon_altitude(-moon_coords.y);
			dome->set_moon_azimuth(-moon_coords.x);
		}
		dome->set_celestial_north_pole(Vector3(0, (real_t)std::sin(latitude), (real_t)-std::cos(latitude))); // (-Z is north)
		if (stars) {
			dome->get_sky_material()->set_shader_parameter("star_tilt", latitude - HALF_PI);
			dome->get_sky_material()->set_shader_parameter("star_rotation", -sideral_time);
		}
	}
	dome->update_moon_coords();
}

void TimeOfDay::compute_simple_sun_coords() {
	const double altitude = get_current_time_utc0() * RADIANS_PER_HOUR + longitude;
	sun_coords.y = (real_t)(kPi - altitude);
	sun_coords.x = (real_t)latitude;
}

void TimeOfDay::compute_simple_moon_coords() {
	moon_coords.y = (real_t)((kPi - (double)sun_coords.y) + (double)moon_coords_offset.y);
	moon_coords.x = (real_t)((kPi + (double)sun_coords.x) + (double)moon_coords_offset.x);
}

void TimeOfDay::compute_realistic_sun_coords() {
	const double days = get_time_scale();
	OrbitalElements sun;
	sun.w = 282.9404 + 4.70935e-5 * days;
	sun.e = 0.016709 - 1.151e-9 * days;
	sun.M = rev(356.0470 + 0.9856002585 * days);

	// the eccentric anomaly, then the distance and the true anomaly
	const double mean = Math::deg_to_rad(sun.M);
	const double eccentric = Math::deg_to_rad(sun.M + Math::rad_to_deg(sun.e * std::sin(mean) * (1.0 + sun.e * std::cos(mean))));
	const double xv = std::cos(eccentric) - sun.e;
	const double yv = std::sin(eccentric) * std::sqrt(1.0 - sun.e * sun.e);
	const double r = std::sqrt(xv * xv + yv * yv);
	const double longitude_sun = std::fmod(std::atan2(yv, xv) + Math::deg_to_rad(sun.w) + kTau, kTau);

	// ecliptic to equatorial
	const double oblecl = get_oblecl();
	const double ys = r * std::sin(longitude_sun);
	const double xe = r * std::cos(longitude_sun);
	const double ye = ys * std::cos(oblecl);
	const double ze = ys * std::sin(oblecl);
	const double right_ascension = std::atan2(ye, xe);
	const double declination = std::atan2(ze, std::sqrt(xe * xe + ye * ye));

	// the local sidereal time
	const double mean_longitude = std::fmod(Math::deg_to_rad(sun.w + sun.M) + kTau, kTau);
	sideral_time = mean_longitude + kPi + get_current_time_utc0() * RADIANS_PER_HOUR + longitude;

	const Horizontal at(sideral_time - right_ascension, declination, latitude);
	sun_coords.x = (real_t)(std::atan2(at.y, at.x) + kPi);
	sun_coords.y = (real_t)(HALF_PI - std::asin(CLAMP(at.z, -1.0, 1.0)));
}

void TimeOfDay::compute_realistic_moon_coords() {
	const double days = get_time_scale();
	OrbitalElements moon;
	moon.N = rev(125.1228 - 0.0529538083 * days);
	moon.i = 5.1454;
	moon.w = rev(318.0634 + 0.1643573223 * days);
	moon.a = 60.2666;
	moon.e = 0.054900;
	moon.M = rev(115.3654 + 13.0649929509 * days);

	const double node = Math::deg_to_rad(moon.N);
	const double inclination = Math::deg_to_rad(moon.i);
	const double mean = Math::deg_to_rad(moon.M);
	const double eccentric = Math::deg_to_rad(moon.M + Math::rad_to_deg(moon.e * std::sin(mean) * (1.0 + moon.e * std::cos(mean))));
	const double xv = moon.a * (std::cos(eccentric) - moon.e);
	const double yv = moon.a * std::sqrt(1.0 - moon.e * moon.e) * std::sin(eccentric);
	const double r = std::sqrt(xv * xv + yv * yv);
	const double along = std::atan2(yv, xv) + Math::deg_to_rad(moon.w);

	// its place in space, then its ecliptic longitude and latitude
	const double x = r * (std::cos(node) * std::cos(along) - std::sin(node) * std::sin(along) * std::cos(inclination));
	const double y = r * (std::sin(node) * std::cos(along) + std::cos(node) * std::sin(along) * std::cos(inclination));
	const double z = r * (std::sin(along) * std::sin(inclination));
	const double ecliptic_longitude = std::atan2(y, x);
	const double ecliptic_latitude = std::atan2(z, std::sqrt(x * x + y * y));
	const double xg = std::cos(ecliptic_longitude) * std::cos(ecliptic_latitude);
	const double yg = std::sin(ecliptic_longitude) * std::cos(ecliptic_latitude);
	const double zg = std::sin(ecliptic_latitude);

	// ecliptic to equatorial
	const double oblecl = get_oblecl();
	const double ye = yg * std::cos(oblecl) - zg * std::sin(oblecl);
	const double ze = yg * std::sin(oblecl) + zg * std::cos(oblecl);
	const double right_ascension = std::atan2(ye, xg);
	const double declination = std::atan2(ze, std::sqrt(xg * xg + ye * ye));

	const Horizontal at(sideral_time - right_ascension, declination, latitude);
	moon_coords.x = (real_t)(std::atan2(at.y, at.x) + kPi);
	moon_coords.y = (real_t)(HALF_PI - std::atan2(at.z, std::sqrt(at.x * at.x + at.y * at.y)));
}
