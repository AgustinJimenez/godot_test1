class_name Enemy
extends CharacterBody3D
## One living enemy, driven entirely by its EnemyDef: senses (sight with an awareness meter,
## hearing,
## smell, being hurt), a temperament that decides what noticing the target means, attacks with a
## wind-up / contact / recovery, flinching, fleeing and dying. Build one with EnemyFactory.create().
##
## The body only needs an AnimationPlayer (see EnemyVisual); the AI never touches a skeleton.
## "Up" is read from gravity every frame, so it walks a planet as well as a flat floor.

signal state_changed(previous: int, current: int)
signal attack_landed(attack: AttackDef, target: Node)
signal enemy_died(enemy: Enemy)
## What it dropped (an Array of {item, count}) and where: the world turns it into pickups.
signal loot_dropped(drops: Array, position: Vector3)

## kg: a blow's knockback (m/s) times this is the impulse the player's hit() wants (its BODY_MASS).
const TARGET_MASS := 78.0

enum State { IDLE, WANDER, INVESTIGATE, CHASE, STALK, ATTACK, STAGGER, FLEE, SEARCH, DEAD }

var def: EnemyDef
var health: Health
var nav: NavigationAgent3D
var voice: AudioStreamPlayer3D  ## its cries (idle, alert, attack, hit, death)
var effects: AudioStreamPlayer3D  ## blows landing and the body falling
var visual: EnemyVisual
var state: int = State.IDLE
var target: Node3D
## 0..1: how sure it is of the target. At 1 it acts on it.
var awareness := 0.0
var alerted := false
var provoked := false  ## hurt by the target (a territorial animal's trigger)
var last_known := Vector3.ZERO
var has_last_known := false
var home := Vector3.ZERO
var up := Vector3.UP

var _state_time := 0.0
var _since_perceived := 0.0
var _wander_point := Vector3.ZERO
var _idle_for := 2.0
var _cooldowns: Dictionary = {}
var _attack: AttackDef
var _attack_time := 0.0
var _attack_landed := false
var _stalk_for := 3.0
var _stalk_side := 1.0
var _flee_calm := 0.0
var _nav_repath := 0.0
var _stuck_time := 0.0
var _avoid_side := 0.0  ## which way it is going round an obstacle (+1 left, -1 right, 0 none)
var _avoid_hold := 0.0
var _last_position := Vector3.ZERO
var _knock := Vector3.ZERO  ## knockback velocity, decays
var _walk := Vector3.ZERO  ## the horizontal velocity the legs produce
var _noise_cooldown := 0.0
var _idle_sound_in := 4.0
var _voice_lock := 0.0


func _ready() -> void:
	home = global_position
	_last_position = global_position
	add_to_group(&"enemies")
	_idle_for = randf_range(1.0, 4.0)
	if health != null:
		health.hit.connect(_on_hit)
		health.died.connect(_on_died)


func _physics_process(delta: float) -> void:
	if state == State.DEAD:
		_settle(delta)
		return
	up = -get_gravity().normalized() if get_gravity().length() > 0.001 else Vector3.UP
	up_direction = up
	_state_time += delta
	_noise_cooldown = maxf(_noise_cooldown - delta, 0.0)
	_voice_lock = maxf(_voice_lock - delta, 0.0)
	_idle_calls(delta)
	for key: StringName in _cooldowns.keys():
		_cooldowns[key] = maxf(float(_cooldowns[key]) - delta, 0.0)
	_update_target()
	_sense(delta)
	_think(delta)
	_animate()


# --- the world the enemy lives in -------------------------------------------------------------


func _flat(v: Vector3) -> Vector3:
	return v - up * v.dot(up)


func _forward() -> Vector3:
	return _flat(-global_transform.basis.z).normalized()


func _distance_to(point: Vector3) -> float:
	return _flat(point - global_position).length()


func _update_target() -> void:
	if target == null or not is_instance_valid(target):
		target = get_tree().get_first_node_in_group(&"player") as Node3D
	if target != null:
		var th := target.get_node_or_null(^"Health") as Health
		if th != null and th.is_dead():
			target = null
			alerted = false
			awareness = 0.0


# --- sound ----------------------------------------------------------------------------------------


## Plays one of the def's sounds for `event` on `speaker` (the voice by default); a cry does not cut
## off the one before it.
func _sound(
	event: StringName, speaker: AudioStreamPlayer3D = null, pitch_spread: float = 0.1
) -> void:
	var player := speaker if speaker != null else voice
	if player == null:
		return
	var files: Array = def.sounds.get(event, [])
	if files.is_empty():
		return
	if player == voice and player.playing and _voice_lock > 0.0:
		return
	player.stream = load(String(files[randi() % files.size()])) as AudioStream
	player.pitch_scale = (
		def.voice_pitch * randf_range(1.0 - pitch_spread, 1.0 + pitch_spread)
		if player == voice
		else randf_range(1.0 - pitch_spread, 1.0 + pitch_spread)
	)
	player.play()
	if player == voice:
		_voice_lock = 0.4


## A calm call now and then while it is near the player (a far enemy stays silent: nobody would hear
## it).
func _idle_calls(delta: float) -> void:
	if voice == null or state not in [State.IDLE, State.WANDER, State.SEARCH, State.INVESTIGATE]:
		return
	_idle_sound_in -= delta
	if _idle_sound_in > 0.0:
		return
	_idle_sound_in = randf_range(6.0, 14.0)
	if target != null and global_position.distance_to(target.global_position) < def.voice_range:
		_sound(&"idle")


# --- senses ------------------------------------------------------------------------------------


func _can_see(who: Node3D) -> bool:
	var to := who.global_position - global_position
	var flat := _flat(to)
	if flat.length() > def.vision_range:
		return false
	if (
		flat.length() > 0.5
		and rad_to_deg(_forward().angle_to(flat.normalized())) > def.vision_angle_deg * 0.5
	):
		return false
	var eye := global_position + up * minf(def.capsule_height * 0.9, 1.6)
	var aim := who.global_position + up * 1.0
	var query := PhysicsRayQueryParameters3D.create(eye, aim, 1)
	query.exclude = [get_rid()]
	return get_world_3d().direct_space_state.intersect_ray(query).is_empty()


func _sense(delta: float) -> void:
	if target == null:
		awareness = maxf(awareness - delta * 0.5, 0.0)
		return
	var distance := _distance_to(target.global_position)
	var perceived := false
	if _can_see(target):
		var closeness := clampf(distance / maxf(def.vision_range, 0.1), 0.2, 1.0)
		awareness += delta / maxf(def.notice_time * closeness, 0.05)
		perceived = true
	elif def.smell_range > 0.0 and distance <= def.smell_range:
		awareness += delta / maxf(def.notice_time * 2.0, 0.1)
		perceived = true
	else:
		awareness -= delta / maxf(def.notice_time * 3.0, 0.1)
	awareness = clampf(awareness, 0.0, 1.0)
	if perceived:
		_since_perceived = 0.0
		if awareness >= 1.0:
			last_known = target.global_position
			has_last_known = true
			if not alerted:
				_notice(target)
	else:
		_since_perceived += delta


## A noise in the world (EnemyNoise): it turns to where it came from; a loud one close by is as good
## as seeing the target.
func hear_noise(position: Vector3, radius: float, source: Node) -> void:
	if state == State.DEAD or def.hearing_scale <= 0.0:
		return
	var heard_radius := radius * def.hearing_scale
	var distance := global_position.distance_to(position)
	if distance > heard_radius:
		return
	last_known = position
	has_last_known = true
	var loudness := 1.0 - distance / maxf(heard_radius, 0.1)
	awareness = clampf(awareness + 0.4 + loudness * 0.6, 0.0, 1.0)
	if source is Node3D and awareness >= 1.0 and not alerted:
		_notice(source as Node3D)
	elif state in [State.IDLE, State.WANDER]:
		_change(State.INVESTIGATE)


## A pack-mate or horde-mate saw something: it comes too.
func receive_alert(who: Node3D, position: Vector3) -> void:
	if state == State.DEAD or alerted:
		return
	last_known = position
	has_last_known = true
	awareness = 1.0
	_notice(who, false)


func _notice(who: Node3D, call_others: bool = true) -> void:
	alerted = true
	target = who
	awareness = 1.0
	if call_others and def.alert_radius > 0.0:
		for other: Node in get_tree().get_nodes_in_group(&"enemies"):
			if (
				other != self
				and other is Enemy
				and (other as Enemy).def.id == def.id
				and (
					global_position.distance_to((other as Enemy).global_position)
					<= def.alert_radius
				)
			):
				(other as Enemy).receive_alert(who, who.global_position)
	_react_to_target()


## What noticing the target means depends on the animal.
func _react_to_target() -> void:
	match def.temperament:
		EnemyDef.Temperament.HUNTER:
			_change(State.CHASE)
		EnemyDef.Temperament.PREDATOR:
			if _hurt_badly():
				_change(State.FLEE)
			elif _distance_to(target.global_position) > def.territory_radius:
				_stalk_for = randf_range(2.0, 4.0)
				_stalk_side = 1.0 if randf() < 0.5 else -1.0
				_change(State.STALK)
			else:
				_change(State.CHASE)
		EnemyDef.Temperament.TERRITORIAL:
			if provoked or _distance_to(target.global_position) <= def.territory_radius:
				_change(State.CHASE)
			else:
				alerted = false  # watches, does not act: it keeps the awareness and the cue
		EnemyDef.Temperament.SKITTISH:
			_change(State.FLEE)


func _hurt_badly() -> bool:
	return (
		def.flee_health_fraction > 0.0
		and health.current / health.max_health < def.flee_health_fraction
	)


# --- decisions -----------------------------------------------------------------------------------


func _change(next: int) -> void:
	if next == state:
		return
	var previous := state
	state = next
	_state_time = 0.0
	if (
		next in [State.CHASE, State.FLEE, State.STALK]
		and previous in [State.IDLE, State.WANDER, State.INVESTIGATE, State.SEARCH]
	):
		_sound(&"alert")  # it has found something: the cry (a howl, a roar, a snort, a groan)
	_stuck_time = 0.0
	state_changed.emit(previous, next)


func _think(delta: float) -> void:
	match state:
		State.IDLE:
			_do_idle(delta)
		State.WANDER:
			_do_wander(delta)
		State.INVESTIGATE:
			_do_investigate(delta)
		State.CHASE:
			_do_chase(delta)
		State.STALK:
			_do_stalk(delta)
		State.ATTACK:
			_do_attack(delta)
		State.STAGGER:
			_do_stagger(delta)
		State.FLEE:
			_do_flee(delta)
		State.SEARCH:
			_do_search(delta)
	if state != State.DEAD:
		_watch_for_territory()


func _watch_for_territory() -> void:
	# a territorial animal that has noticed the target but held back attacks the moment it crosses the
	# line; a skittish one bolts
	if target == null or state in [State.ATTACK, State.STAGGER, State.FLEE]:
		return
	var distance := _distance_to(target.global_position)
	if (
		def.temperament == EnemyDef.Temperament.TERRITORIAL
		and awareness >= 1.0
		and distance <= def.territory_radius
		and state != State.CHASE
	):
		alerted = true
		_change(State.CHASE)
	elif (
		def.temperament == EnemyDef.Temperament.SKITTISH
		and awareness >= 0.6
		and distance <= def.territory_radius
	):
		alerted = true
		_change(State.FLEE)


func _do_idle(delta: float) -> void:
	_move_flat(Vector3.ZERO, delta)
	if target != null and awareness > 0.2 and has_last_known:
		_turn_toward(last_known, delta)
	if _state_time >= _idle_for and def.wander_radius > 0.0:
		_pick_wander_point()
		_change(State.WANDER)


func _pick_wander_point() -> void:
	var angle := randf() * TAU
	var basis_x := (
		up
		. cross(Vector3.FORWARD if absf(up.dot(Vector3.FORWARD)) < 0.9 else Vector3.RIGHT)
		. normalized()
	)
	var basis_z := basis_x.cross(up)
	_wander_point = (
		home + (basis_x * cos(angle) + basis_z * sin(angle)) * randf_range(2.0, def.wander_radius)
	)
	_idle_for = randf_range(2.0, 6.0)


func _do_wander(delta: float) -> void:
	if _go_to(_wander_point, def.walk_speed, delta, 0.8):
		_change(State.IDLE)
	elif _stuck_time > 1.5:
		_change(State.IDLE)


func _do_investigate(delta: float) -> void:
	if not has_last_known:
		_change(State.IDLE)
		return
	if _go_to(last_known, def.walk_speed * 1.3, delta, 1.2) or _stuck_time > 2.0:
		_change(State.SEARCH)


func _do_search(delta: float) -> void:
	# stand and look about where the target was last known, then go back to its business
	_move_flat(Vector3.ZERO, delta)
	var sweep := sin(_state_time * 1.2) * 1.4
	_turn_toward(global_position + _forward().rotated(up, sweep) * 3.0, delta)
	if _state_time >= def.search_time:
		alerted = false
		awareness = 0.0
		_change(State.WANDER if def.wander_radius > 0.0 else State.IDLE)
		_pick_wander_point()


func _do_chase(delta: float) -> void:
	if target == null:
		_change(State.SEARCH)
		return
	if _hurt_badly():
		_change(State.FLEE)
		return
	var goal := (
		target.global_position
		if (
			_since_perceived < 0.5
			or def.smell_range > 0.0 and _distance_to(target.global_position) <= def.smell_range
		)
		else last_known
	)
	var distance := _distance_to(target.global_position)
	var attack := def.pick_attack(distance, _cooldowns)
	if attack != null and _since_perceived < 1.5:
		_start_attack(attack)
		return
	_go_to(
		goal,
		def.run_speed,
		delta,
		def.close_in_distance(),
		target if _since_perceived < 0.5 else null
	)
	# it gives up when it has gone to where it last knew the target and found nothing (or, if it cannot
	# get there, long after): not on a timer that runs out
	# while it is still walking (a zombie 60 m off would never arrive)
	var arrived := (
		not has_last_known or _distance_to(last_known) < maxf(def.close_in_distance(), 2.0)
	)
	if (arrived and _since_perceived > 1.0) or _since_perceived > def.lose_interest_time * 5.0:
		_change(State.SEARCH)


func _do_stalk(delta: float) -> void:
	if target == null:
		_change(State.SEARCH)
		return
	if _hurt_badly():
		_change(State.FLEE)
		return
	var to := _flat(target.global_position - global_position)
	var distance := to.length()
	# circle the target at the stalking distance, eyes on it
	var tangent := to.normalized().cross(up) * _stalk_side
	var radial := distance - def.territory_radius * 0.6
	var wanted := (
		(tangent + to.normalized() * clampf(radial, -1.0, 1.0) * 0.8).normalized()
		* def.walk_speed
		* 0.55
	)
	_move_flat(wanted, delta)
	_turn_toward(target.global_position, delta)
	if _state_time >= _stalk_for or distance <= def.territory_radius * 0.5:
		_change(State.CHASE)


func _do_flee(delta: float) -> void:
	if target == null:
		_change(State.IDLE)
		return
	var away := _flat(global_position - target.global_position)
	var distance := away.length()
	away = away.normalized() if distance > 0.01 else _forward()
	var goal := global_position + away * 12.0
	_go_to(goal, def.run_speed, delta, 1.0)
	# cornered: a fleeing animal with teeth fights when the target is on it and it cannot get away
	var attack := def.pick_attack(distance, _cooldowns)
	if attack != null and (_stuck_time > 0.6 or distance < def.max_reach() * 0.7):
		_start_attack(attack)
		return
	if distance > maxf(def.territory_radius * 2.5, 15.0):
		_flee_calm += delta
		if _flee_calm > 2.0:
			_flee_calm = 0.0
			alerted = false
			awareness = 0.0
			_change(State.IDLE)
	else:
		_flee_calm = 0.0


func _do_stagger(delta: float) -> void:
	_move_flat(Vector3.ZERO, delta)
	if _state_time >= _stagger_length:
		_change(
			(
				State.CHASE
				if alerted and target != null and not _hurt_badly()
				else (State.FLEE if _hurt_badly() else State.SEARCH)
			)
		)


var _stagger_length := 0.3

# --- attacking -----------------------------------------------------------------------------------


func _start_attack(attack: AttackDef) -> void:
	_attack = attack
	_attack_time = 0.0
	_attack_landed = false
	_cooldowns[attack.attack_name] = attack.cooldown + attack.total_time()
	_change(State.ATTACK)
	_sound(&"attack")
	var length := visual.length_of(attack.clip) if visual != null else 0.0
	var speed := length / attack.total_time() if length > 0.0 else 1.0
	if visual != null:
		visual.play(attack.clip, speed, 0.1)


func _do_attack(delta: float) -> void:
	_attack_time += delta
	var attack := _attack
	if attack == null:
		_change(State.CHASE)
		return
	if _attack_time < attack.contact_time and target != null:
		_turn_toward(target.global_position, delta * 1.5)
	var drive := Vector3.ZERO
	if attack.kind == AttackDef.Kind.POUNCE and _attack_time < attack.contact_time:
		drive = _forward() * attack.lunge_speed
	_move_flat(drive, delta, 30.0)
	if not _attack_landed and _attack_time >= attack.contact_time:
		_attack_landed = true
		_resolve_attack(attack)
	if _attack_time >= attack.total_time():
		_attack = null
		if alerted and target != null:
			_change(
				(
					State.FLEE
					if (_hurt_badly() or def.temperament == EnemyDef.Temperament.SKITTISH)
					else State.CHASE
				)
			)
		else:
			_change(State.SEARCH)


func _resolve_attack(attack: AttackDef) -> void:
	if attack.kind == AttackDef.Kind.PROJECTILE:
		_launch_projectile(attack)
		return
	if _noise_cooldown <= 0.0 and attack.noise_radius > 0.0:
		_noise_cooldown = 0.5
		EnemyNoise.emit(get_tree(), global_position, attack.noise_radius, self)
	if target == null:
		return
	var to := _flat(target.global_position - global_position)
	var distance := to.length()
	if distance > attack.reach + 0.35:
		return
	if distance > 0.2 and rad_to_deg(_forward().angle_to(to.normalized())) > attack.cone_degrees:
		return
	var target_health := target.get_node_or_null(^"Health") as Health
	if target_health == null:
		return
	var direction := to.normalized() if distance > 0.01 else _forward()
	var info := (
		DamageInfo
		. make(attack.damage, attack.damage_type, self)
		. at(target.global_position + up * 1.0, -direction, direction)
		. pushing(attack.knockback, attack.stagger)
	)
	if target_health.apply_hit(info) > 0.0:
		attack_landed.emit(attack, target)
		_sound(&"impact", effects)
		# the blow shoves the target: the player's own hit() (a stagger, a fall when it is hard); anything
		# else gets a plain push
		if target.has_method(&"hit"):
			target.hit(direction * attack.knockback * TARGET_MASS)
		elif target.has_method(&"apply_knockback"):
			target.apply_knockback(direction * attack.knockback)


# --- being hurt and dying ---------------------------------------------------------------------


func _on_hit(info: DamageInfo, applied: float) -> void:
	if state == State.DEAD or applied <= 0.0:
		return
	if info.source is Node3D and info.source != self:
		provoked = true
		if not alerted:
			last_known = (info.source as Node3D).global_position
			has_last_known = true
			_notice(info.source as Node3D)
	_knock += _flat(info.direction) * info.knockback
	_bleed(applied)
	_sound(&"hit")
	_sound(&"impact", effects)
	var flinch := info.stagger
	if flinch <= 0.0 and applied >= def.flinch_damage:
		flinch = def.flinch_time
	if _hurt_badly() and state != State.FLEE:
		_attack = null
		_change(State.FLEE)
		return
	if flinch <= 0.0:
		return
	# a blow staggers it unless it is already past the wind-up of its own attack (then the attack lands
	# first)
	var winding_up := (
		state == State.ATTACK and _attack != null and _attack_time < _attack.contact_time * 0.6
	)
	if state != State.ATTACK or winding_up:
		_stagger_length = flinch
		_attack = null
		_change(State.STAGGER)
		if visual != null:
			visual.play(&"hit", 1.0, 0.05)


func _on_died() -> void:
	if state == State.DEAD:
		return
	_change(State.DEAD)
	remove_from_group(&"enemies")
	collision_layer = 0
	velocity = Vector3.ZERO
	if visual != null:
		visual.play(&"death", 1.0, 0.1)
	_voice_lock = 0.0
	_pool_of_blood()
	if voice != null:
		voice.stop()
	_sound(&"death")
	get_tree().create_timer(0.6).timeout.connect(_play_fall)
	_drop_loot()
	enemy_died.emit(self)
	if def.corpse_seconds > 0.0:
		get_tree().create_timer(def.corpse_seconds).timeout.connect(queue_free)


## Where world effects go: the current scene, or this enemy's own parent when there is none (a test
## run).
func _world_root() -> Node:
	return get_tree().current_scene if get_tree().current_scene != null else get_parent()


## A small splat on the ground near the wound (more for a bigger blow).
func _bleed(applied: float) -> void:
	if def.blood_amount <= 0.0 or not is_inside_tree() or randf() > 0.7:
		return
	var spot := (
		global_position + _flat(Vector3(randf_range(-0.5, 0.5), 0.0, randf_range(-0.5, 0.5)))
	)
	var radius := clampf(0.12 + applied / 160.0, 0.12, 0.45) * def.blood_amount
	BloodDecal.spawn(_world_root(), spot, up, radius, def.blood_colour, 0.4)


## The pool that spreads under the body while it settles.
func _pool_of_blood() -> void:
	if def.blood_amount <= 0.0 or not is_inside_tree():
		return
	var radius := def.capsule_radius * 2.4 * def.blood_amount
	BloodDecal.spawn(_world_root(), global_position, up, radius, def.blood_colour, 7.0, 150.0)


## A lobbed blob at where the target will be (it leads a walking target a little).
func _launch_projectile(attack: AttackDef) -> void:
	if target == null:
		return
	var mouth := global_position + up * minf(def.capsule_height * 0.85, 1.6) + _forward() * 0.3
	var lead := Vector3.ZERO
	if target is CharacterBody3D:
		lead = (
			(target as CharacterBody3D).velocity
			* (mouth.distance_to(target.global_position) / maxf(attack.projectile_speed, 1.0))
		)
	var aim := target.global_position + up * 1.1 + Vector3(lead.x, 0.0, lead.z)
	var blow := DamageInfo.make(attack.damage, attack.damage_type, self).pushing(
		attack.knockback, attack.stagger
	)
	EnemyProjectile.launch(
		_world_root(), mouth, aim, attack.projectile_speed, blow, self, attack.projectile_gravity
	)
	attack_landed.emit(attack, target)
	_sound(&"impact", effects)


func _play_fall() -> void:
	if is_inside_tree():
		_sound(&"fall", effects, 0.15)


func _drop_loot() -> void:
	var drops: Array = []
	for entry: Dictionary in def.loot:
		if randf() > float(entry.get("chance", 1.0)) or not entry.has("item"):
			continue
		var count := randi_range(int(entry.get("min", 1)), int(entry.get("max", 1)))
		if count > 0:
			drops.append({"item": entry["item"], "count": count})
	if not drops.is_empty():
		loot_dropped.emit(drops, global_position)


func _settle(delta: float) -> void:
	velocity = _knock
	_knock = _knock.move_toward(Vector3.ZERO, 12.0 * delta)
	if not is_on_floor():
		velocity += get_gravity() * delta
	move_and_slide()


# --- movement ------------------------------------------------------------------------------------


## Walk toward `point` (the navmesh when there is one, straight otherwise). Returns true when within
## `arrive` of it.
func _go_to(
	point: Vector3, speed: float, delta: float, arrive: float, look_at_target: Node3D = null
) -> bool:
	var distance := _distance_to(point)
	if distance <= arrive:
		_move_flat(Vector3.ZERO, delta)
		return true
	var step_goal := point
	var map := nav.get_navigation_map() if nav != null else RID()
	if (
		nav != null
		and map.is_valid()
		and NavigationServer3D.map_get_iteration_id(map) > 0
		and not NavigationServer3D.map_get_regions(map).is_empty()
	):
		_nav_repath -= delta
		if _nav_repath <= 0.0 or nav.target_position.distance_to(point) > 1.0:
			nav.target_position = point
			_nav_repath = 0.3
		if not nav.is_navigation_finished():
			var next_step := nav.get_next_path_position()
			# (a path with no real next point: walk straight)
			if _flat(next_step - global_position).length() > 0.05:
				step_goal = next_step
	var heading := _flat(step_goal - global_position)
	heading = heading.normalized() if heading.length() > 0.01 else _forward()
	heading = _avoid_obstacles(heading, delta)
	heading = _separate(heading)
	_move_flat(heading * speed, delta)
	if look_at_target != null:
		_turn_toward(look_at_target.global_position, delta)
	else:
		_turn_to_direction(heading, delta)
	# stuck: asked to move, went nowhere
	if _flat(global_position - _last_position).length() < speed * delta * 0.15:
		_stuck_time += delta
	else:
		_stuck_time = 0.0
	_last_position = global_position
	return false


## Steering round obstacles without a navmesh: if the way ahead is blocked it picks the side with
## more room, commits to it for a moment (so it follows a wall
## instead of flipping each frame) and keeps sidestepping until the line to the goal is clear again.
func _avoid_obstacles(heading: Vector3, delta: float) -> Vector3:
	var from := global_position + up * 0.5
	var space := get_world_3d().direct_space_state
	_avoid_hold = maxf(_avoid_hold - delta, 0.0)
	if _blocked_distance(space, from, heading, 2.6) < 0.0:  # (clear ahead)
		if _avoid_hold <= 0.0:
			_avoid_side = 0.0
		return heading if _avoid_side == 0.0 else heading.rotated(up, _avoid_side * 0.5)
	if _avoid_side == 0.0:
		var left := _blocked_distance(space, from, heading.rotated(up, 0.8), 5.0)
		var right := _blocked_distance(space, from, heading.rotated(up, -0.8), 5.0)
		var left_room := 5.0 if left < 0.0 else left
		var right_room := 5.0 if right < 0.0 else right
		_avoid_side = 1.0 if left_room >= right_room else -1.0
	_avoid_hold = 1.4
	return heading.rotated(up, _avoid_side * 1.25)


## How far (m) the ray from `from` along `direction` runs before it meets something, or -1 if it
## reaches `length` clear.
func _blocked_distance(
	space: PhysicsDirectSpaceState3D, from: Vector3, direction: Vector3, length: float
) -> float:
	var query := PhysicsRayQueryParameters3D.create(from, from + direction * length, 1)
	query.exclude = [get_rid()]
	var hit := space.intersect_ray(query)
	return -1.0 if hit.is_empty() else from.distance_to(hit["position"])


func _separate(heading: Vector3) -> Vector3:
	var push := Vector3.ZERO
	for other: Node in get_tree().get_nodes_in_group(&"enemies"):
		if other == self or not other is Node3D:
			continue
		var away := _flat(global_position - (other as Node3D).global_position)
		var gap := away.length()
		if gap < def.capsule_radius * 2.4 and gap > 0.001:
			push += away.normalized() * (1.0 - gap / (def.capsule_radius * 2.4))
	return (heading + push * 0.8).normalized() if push != Vector3.ZERO else heading


## Accelerate the horizontal velocity to `wanted` (keeps the vertical part to gravity), add the
## knockback and move.
func _move_flat(wanted: Vector3, delta: float, acceleration: float = -1.0) -> void:
	var accel := def.acceleration if acceleration < 0.0 else acceleration
	_walk = _walk.move_toward(wanted, accel * delta)
	_knock = _knock.move_toward(Vector3.ZERO, 10.0 * delta)
	var vertical := up * velocity.dot(up)
	if is_on_floor():
		vertical = Vector3.ZERO
	else:
		vertical += get_gravity() * delta
	velocity = _walk + _knock + vertical
	move_and_slide()


func _turn_toward(point: Vector3, delta: float) -> void:
	var to := _flat(point - global_position)
	if to.length() > 0.05:
		_turn_to_direction(to.normalized(), delta)


func _turn_to_direction(direction: Vector3, delta: float) -> void:
	var angle := _forward().signed_angle_to(direction, up)
	var step := clampf(angle, -def.turn_speed * delta, def.turn_speed * delta)
	global_rotate(up, step)


# --- animation -----------------------------------------------------------------------------------


func _animate() -> void:
	if visual == null or state in [State.ATTACK, State.STAGGER, State.DEAD]:
		return
	var speed := _walk.length()
	if speed < 0.12:
		visual.play(&"idle", 1.0)
	elif (
		speed < (def.walk_speed + def.run_speed) * 0.5
		or state in [State.WANDER, State.INVESTIGATE, State.STALK]
	):
		var stalking := state == State.STALK
		var clip_speed := def.stalk_clip_speed if stalking else def.walk_clip_speed
		visual.play(
			&"stalk" if stalking else &"walk",
			clampf(speed / maxf(clip_speed if clip_speed > 0.0 else def.walk_speed, 0.1), 0.4, 2.4)
		)
	else:
		visual.play(
			&"run",
			clampf(
				(
					speed
					/ maxf(def.run_clip_speed if def.run_clip_speed > 0.0 else def.run_speed, 0.1)
				),
				0.5,
				2.0
			)
		)


## The player and other bodies may push this enemy.
func apply_knockback(push: Vector3) -> void:
	_knock += _flat(push)
