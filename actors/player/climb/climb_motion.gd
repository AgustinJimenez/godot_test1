class_name ClimbMotion
extends RefCounted
## The motion maths of the climb's states (task 109): native (`ClimbMotionNative`, native/planet_crust/src/climb_motion_native.cpp) when the library is loaded, the same formulas in script as the fallback
## and the reference the lab compares them with (`use_native = false` runs the script). PlayerClimb keeps the input, the states and the transitions.

static var use_native := true
static var _native: Object = null


static func _n() -> Object:
	if not use_native:
		return null
	if _native == null and ClassDB.class_exists(&"ClimbMotionNative"):
		_native = ClassDB.instantiate(&"ClimbMotionNative")
	return _native


## {ok, velocity, time, reject}: the ballistic launch from `from` that ends at `target` rising slowly when it goes up.
static func leap_launch(from: Vector3, target: Vector3, gravity: float, arrive_speed: float, max_speed: float, min_time: float, max_up: float, grab_speed_y: float) -> Dictionary:
	var native := _n()
	if native != null:
		return native.call(&"leap_launch", from, target, gravity, arrive_speed, max_speed, min_time, max_up, grab_speed_y)
	var g := maxf(gravity, 1.0)
	var delta := target - from
	var flat := Vector3(delta.x, 0.0, delta.z)
	var dy := delta.y
	var t := 0.0
	if dy > 0.3:
		t = (-arrive_speed + sqrt(arrive_speed * arrive_speed + 2.0 * g * dy)) / g
	t = maxf(t, flat.length() / max_speed)
	t = maxf(t, min_time)
	var vy := (dy + 0.5 * g * t * t) / t
	if vy - g * t > grab_speed_y or vy > max_up:
		return {"ok": false, "time": t, "velocity": Vector3.ZERO, "reject": "vy %.2f end %.2f t %.2f dy %.2f flat %.2f g %.2f" % [vy, vy - g * t, t, dy, flat.length(), g]}
	return {"ok": true, "time": t, "velocity": flat / t + Vector3.UP * vy}


static func vault_position(from: Vector3, land: Vector3, top_y: float, clearance: float, p: float) -> Vector3:
	var native := _n()
	if native != null:
		return native.call(&"vault_position", from, land, top_y, clearance, p)
	var s := smoothstep(0.0, 1.0, p)
	var pos := from.lerp(land, s)
	var clear := maxf(top_y - from.y, 0.0) + clearance
	var arc := sin(PI * smoothstep(0.1, 0.9, p)) * clear
	pos.y = lerpf(from.y, land.y, s) + arc
	return pos


static func slide_speed(speed0: float, t: float, time: float) -> float:
	var native := _n()
	if native != null:
		return native.call(&"slide_speed", speed0, t, time)
	return speed0 * pow(1.0 - clampf(t / time, 0.0, 1.0), 1.4)


static func wall_run_step(dir: Vector3, speed: float, vy: float, normal: Vector3, distance: float, target_distance: float, delta: float) -> Vector3:
	var native := _n()
	if native != null:
		return native.call(&"wall_run_step", dir, speed, vy, normal, distance, target_distance, delta)
	return dir * speed * delta + Vector3.UP * vy * delta + (-normal) * (distance - target_distance) * minf(delta * 8.0, 1.0)


static func pole_position(axis: Vector3, radius: float, offset: float, angle: float, y: float) -> Vector3:
	var native := _n()
	if native != null:
		return native.call(&"pole_position", axis, radius, offset, angle, y)
	return Vector3(axis.x, y, axis.z) + Vector3(sin(angle), 0.0, cos(angle)) * (radius + offset)


## (speed, distance along the line) after `delta`.
static func zip_advance(speed: float, t: float, length: float, dir_y: float, accel: float, max_speed: float, delta: float) -> Vector2:
	var native := _n()
	if native != null:
		return native.call(&"zip_advance", speed, t, length, dir_y, accel, max_speed, delta)
	var downhill := clampf(-dir_y, 0.0, 1.0)
	var new_speed := minf(speed + (accel * (0.4 + downhill)) * delta, max_speed)
	return Vector2(new_speed, minf(t + new_speed * delta, length))


## (the turn this frame in rad, the share of the walk speed it keeps): a body on a beam faces the way it goes and walks only once the turn left is small.
static func beam_turn(angle: float, max_rate: float, walk_from: float, walk_to: float, delta: float) -> Vector2:
	var native := _n()
	if native != null:
		return native.call(&"beam_turn", angle, max_rate, walk_from, walk_to, delta)
	return Vector2(clampf(angle, -max_rate * delta, max_rate * delta), 1.0 - smoothstep(walk_from, walk_to, absf(angle)))


static func cover_velocity(along: Vector3, input_x: float, speed: float, normal: Vector3, gap: float, distance: float, blend: float) -> Vector3:
	var native := _n()
	if native != null:
		return native.call(&"cover_velocity", along, input_x, speed, normal, gap, distance, blend)
	return along * input_x * speed + (-normal) * (gap - distance) * 6.0 * blend
