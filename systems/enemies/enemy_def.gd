class_name EnemyDef
extends Resource
## An enemy type as data: its body, senses, temperament, attacks and drops. One .tres per kind
## (zombie, runner, wolf, boar, bear, deer...); EnemyFactory turns it into a living Enemy.

enum Archetype { HUMANOID, QUADRUPED }
## HUNTER: relentless once it notices you (zombies). TERRITORIAL: leaves you alone until you come
## within its territory or hurt it (boar, bear).
## PREDATOR: stalks and circles before it pounces, runs when badly hurt (wolf). SKITTISH: flees from
## threats, bites only when cornered (deer).
enum Temperament { HUNTER, TERRITORIAL, PREDATOR, SKITTISH }

@export var id: StringName = &"zombie"
@export var display_name: String = "Zombie"
@export var archetype: Archetype = Archetype.HUMANOID
@export var temperament: Temperament = Temperament.HUNTER
## The body to show: for quadrupeds the model scene (with a Skeleton3D and AnimationPlayer);
## humanoids are generated.
@export var visual_scene: PackedScene
## Logical clip name -> animation name in the visual's AnimationPlayer: idle, walk, run, attack,
## hit, death, ... (see EnemyVisual).
@export var clips: Dictionary = {}
@export var visual_scale: float = 1.0
@export var visual_yaw_degrees: float = 180.0

@export_group("Body")
@export var capsule_radius: float = 0.4
@export var capsule_height: float = 1.8
@export var max_health: float = 100.0
@export var armor: float = 0.0
@export var resistances: Dictionary = {}
@export var head_multiplier: float = 2.0
@export var limb_multiplier: float = 0.75
## Where the head starts / the limbs end above the feet (m): the zones headshots are read from.
@export var head_height: float = 1.5
@export var limb_height: float = 0.55

@export_group("Movement")
@export var walk_speed: float = 1.0
@export var run_speed: float = 2.6
@export var turn_speed: float = 5.0
@export var acceleration: float = 8.0
@export var wander_radius: float = 8.0
@export var step_height: float = 0.4
## The ground speed (m/s) the walk, stalk and run animations cover at normal playback (0 = the def's
## own walk / run speed). The AI plays them in the ratio of the real
## speed to this, so the feet do not slide.
@export var walk_clip_speed: float = 0.0
@export var stalk_clip_speed: float = 0.0
@export var run_clip_speed: float = 0.0

@export_group("Senses")
@export var vision_range: float = 14.0
@export var vision_angle_deg: float = 110.0
## Seconds in plain sight to notice the target at a distance (it is faster up close).
@export var notice_time: float = 1.2
## Hearing: how much of a noise's radius this enemy hears (1 = all, 0 = deaf).
@export_range(0.0, 2.0, 0.05) var hearing_scale: float = 1.0
## Smell: it knows where the target is within this range even with no line of sight (0 = none).
@export var smell_range: float = 0.0
## Seconds without perceiving the target before it gives up the chase and searches.
@export var lose_interest_time: float = 6.0
@export var search_time: float = 6.0

@export_group("Combat")
@export var attacks: Array[AttackDef] = []
## Seconds it flinches when a blow carries no stagger of its own but does at least `flinch_damage`.
@export var flinch_time: float = 0.35
@export var flinch_damage: float = 20.0
## Predators and skittish animals run when health falls under this share (0 = never).
@export_range(0.0, 1.0, 0.05) var flee_health_fraction: float = 0.0
## TERRITORIAL: how close the target may come before it attacks (m). PREDATOR: the circling
## distance. SKITTISH: the distance it bolts at.
@export var territory_radius: float = 8.0
## Enemies of the same kind within this range (m) are called when this one notices the target (a
## pack, a horde).
@export var alert_radius: float = 0.0

@export_group("Sound")
## event -> Array of sound file paths (a random one is played, pitched by `voice_pitch` and a little
## at random): idle (now and then, calm), alert (it notices
## the target), attack (the wind-up), hit (hurt), death, impact (its blow lands), fall (the body
## drops).
@export var sounds: Dictionary = {}
@export var voice_pitch: float = 1.0
@export var voice_range: float = 45.0  ## metres it can be heard from

@export_group("Blood")
## It bleeds: splats on the ground when hurt and a pool under the corpse (0 = none).
@export var blood_amount: float = 1.0
@export var blood_colour: Color = Color(0.3, 0.015, 0.015)

@export_group("Display")
## A small health bar over the head that shows when it fights or has just been hurt.
@export var show_health_bar := true
@export var health_bar_scale := 1.0

@export_group("Death and drops")
@export var corpse_seconds: float = 20.0
## Each entry: {"item": Item, "chance": 0..1, "min": n, "max": n}
@export var loot: Array[Dictionary] = []


func pick_attack(distance: float, cooldowns: Dictionary) -> AttackDef:
	var candidates: Array[AttackDef] = []
	var total := 0.0
	for attack: AttackDef in attacks:
		if distance > attack.reach or distance < attack.min_range:
			continue
		if float(cooldowns.get(attack.attack_name, 0.0)) > 0.0:
			continue
		candidates.append(attack)
		total += maxf(attack.weight, 0.0)
	if candidates.is_empty():
		return null
	var roll := randf() * total
	for attack: AttackDef in candidates:
		roll -= maxf(attack.weight, 0.0)
		if roll <= 0.0:
			return attack
	return candidates[candidates.size() - 1]


## The longest reach of any attack: how close the enemy must get before it can strike.
func max_reach() -> float:
	var reach := 0.0
	for attack: AttackDef in attacks:
		reach = maxf(reach, attack.reach)
	return reach


## How close a chasing enemy walks up before it stops and strikes: inside the shortest reach of the
## attacks it can use point blank
## (a pounce that needs room does not count), so there is always an attack that applies where it
## stops.
func close_in_distance() -> float:
	var shortest := INF
	for attack: AttackDef in attacks:
		if attack.min_range <= 0.0:
			shortest = minf(shortest, attack.reach)
	if is_inf(shortest):
		shortest = max_reach()
	return shortest * 0.75
