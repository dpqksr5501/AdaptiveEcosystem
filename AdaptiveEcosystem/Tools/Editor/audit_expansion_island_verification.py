"""Verify /Game/Map/LV_IslandExpansion_WP ecological conditions, player interaction, climate, and checkpoint rejection."""

from collections import Counter
import json
import re
import time
import traceback
from pathlib import Path

import unreal as u

MAP = "LV_IslandExpansion_WP"
MAP_PATH = f"/Game/Map/{MAP}"

cmd = u.SystemLibrary.get_command_line()


def arg(key, default=None):
    m = re.search(r"-" + key + r'=(?:"([^"]+)"|(\S+))', cmd, re.I)
    return next((g for g in m.groups() if g is not None), default) if m else default


mode = (arg("ExpansionMode", "baseline") or "baseline").lower()
duration = float(arg("ExpansionSeconds", "240"))
seed = int(arg("EcoV3Seed", "20000"))
out_path = Path(arg("ExpansionOutput", str(Path(u.Paths.project_saved_dir()).resolve() / "FinalVerification_20261203" / f"expansion_{mode}_{seed}.json")))
checkpoint_slot = arg("ExpansionCheckpointSlot", "")

editor = u.get_editor_subsystem(u.UnrealEditorSubsystem)
levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
inspect_lib = u.EcoCreatureInspectionLibrary

PATCH_IDS = (
    "IslandForageWestMeadow",
    "IslandForageNorthForbs",
    "IslandRiverDrift",
    "IslandRiverRoots",
    "IslandRiverSlowShelf",
)

state = {
    "started": time.monotonic(),
    "world_start": None,
    "next_sample": 0.0,
    "next_action": 0.0,
    "climate_applied": False,
    "samples": [],
    "start_traits": None,
    "end_traits": None,
    "checkpoint_reject_checked": False,
    "checkpoint_load_returned": None,
    "shots": 0,
    "aim_armed": False,
    "hunt_targets": [],
    "done": False,
    "error": None,
}

aim_action = u.load_asset("/Game/JWJ/Weapons/IA_AimRifle") if mode == "repeated_hunt" else None
fire_action = u.load_asset("/Game/JWJ/Weapons/IA_FireRifle") if mode == "repeated_hunt" else None


def capture_agent(world, agent_id):
    raw = inspect_lib.capture_agent(world, int(agent_id))
    if isinstance(raw, tuple):
        raw = next((v for v in raw if isinstance(v, str)), "")
    return json.loads(raw) if raw else {}


def capture_traits(runtime):
    raw = runtime.capture_population_traits()
    if isinstance(raw, tuple):
        raw = next((v for v in raw if isinstance(v, str)), "")
    return json.loads(raw) if raw else None


def apply_climate(world, rainfall):
    weather_enum = u.EcoWeatherState.RAIN if rainfall > 0.1 else u.EcoWeatherState.CLEAR
    for adapter in u.GameplayStatics.get_all_actors_of_class(world, u.EcoRegionEnvironmentAdapter):
        adapter.set_editor_property("cycle_rainfall", False)
        adapter.set_editor_property("apply_authored_weather", False)
    for region in u.GameplayStatics.get_all_actors_of_class(world, u.EcologyRegion):
        env = region.get_environment_state()
        env.set_editor_property("rainfall", float(rainfall))
        env.set_editor_property("weather_state", weather_enum)
        region.set_environment_state(env)


def read_snapshot(world, runtime, elapsed):
    fields = []
    for field in u.GameplayStatics.get_all_actors_of_class(world, u.EcoVegetationField):
        raw = field.capture_diagnostics()
        if isinstance(raw, tuple):
            raw = next((v for v in raw if isinstance(v, str)), "{}")
        row = json.loads(raw)
        fields.append({
            "region": row.get("region"),
            "food": row.get("food"),
            "ledger_amount": row.get("ledger_amount"),
            "grown": row.get("grown"),
            "consumed": row.get("consumed"),
            "rain": row.get("rain"),
            "soil": row.get("soil"),
            "instances": row.get("instances"),
        })
    patches = {}
    for pid in PATCH_IDS:
        res = runtime.inspect_fauna_habitat_stock(pid)
        if isinstance(res, tuple):
            if res[0]:
                patches[pid] = float(res[-1])
        elif res is not None:
            patches[pid] = float(res)
    regions = {}
    for region in u.GameplayStatics.get_all_actors_of_class(world, u.EcologyRegion):
        rid = str(region.get_editor_property("region_id"))
        env = region.get_environment_state()
        regions[rid] = {
            "rainfall": float(env.get_editor_property("rainfall")),
            "temperature": float(env.get_editor_property("temperature")),
        }
    ids = inspect_lib.get_authority_agent_ids(world)
    agents = [capture_agent(world, aid) for aid in ids]
    species_counts = dict(Counter(a.get("species") for a in agents if a.get("hp", 0.0) > 0.0))
    deer_life = [
        a.get("life", {})
        for a in agents
        if a.get("species") == "Herbivore" and a.get("hp", 0.0) > 0.0 and isinstance(a.get("life"), dict)
    ]
    deer_fear = [float(l.get("fear", 0.0)) for l in deer_life]
    deer_familiar = [float(l.get("familiarity", 0.0)) for l in deer_life]
    deer_curiosity = [float(l.get("curiosity", 0.0)) for l in deer_life]
    deer_hostility = [float(l.get("hostility", 0.0)) for l in deer_life]
    deer_unknown = [float(l.get("unknown_fear", 0.0)) for l in deer_life]
    combat = runtime.get_combat_diagnostics()
    return {
        "elapsed": round(elapsed, 2),
        "living_total": sum(species_counts.values()),
        "species_counts": species_counts,
        "max_deer_fear": round(max(deer_fear), 4) if deer_fear else 0.0,
        "max_deer_familiarity": round(max(deer_familiar), 4) if deer_familiar else 0.0,
        "max_deer_curiosity": round(max(deer_curiosity), 4) if deer_curiosity else 0.0,
        "max_deer_hostility": round(max(deer_hostility), 4) if deer_hostility else 0.0,
        "max_deer_unknown_fear": round(max(deer_unknown), 4) if deer_unknown else 0.0,
        "nonzero_fear_deer": sum(1 for v in deer_fear if v > 0.001),
        "nonzero_familiar_deer": sum(1 for v in deer_familiar if v > 0.001),
        "nonzero_curiosity_deer": sum(1 for v in deer_curiosity if v > 0.001),
        "combat": {
            "damage_committed": float(combat.damage_committed),
            "hunting_deaths": int(combat.hunting_deaths),
        },
        "fields": fields,
        "patches": patches,
        "regions": regions,
    }


def drive_player_interaction(world, elapsed):
    pc = u.GameplayStatics.get_player_controller(world, 0)
    pawn = pc.get_controlled_pawn() if pc else None
    if not pc or not pawn or not pawn.player_state:
        return
    pawn.player_state.set_invulnerable(True)
    pawn.character_movement.set_movement_mode(u.MovementMode.MOVE_FLYING)

    ids = inspect_lib.get_authority_agent_ids(world)
    agents = [capture_agent(world, aid) for aid in ids]
    grassland_deer = [
        a for a in agents
        if a.get("species") == "Herbivore" and a.get("region") == "Grassland" and a.get("hp", 0.0) > 0.0
        and a.get("native_world_position")
    ]
    if not grassland_deer:
        return

    if mode == "harmless_visit":
        if elapsed < state["next_action"]:
            return
        state["next_action"] = elapsed + 2.0
        idx = int(elapsed // 10.0) % len(grassland_deer)
        target = grassland_deer[idx]
        pos = u.Vector(*target["native_world_position"])
        view = pos + u.Vector(-550.0, 150.0, 96.0)
        pawn.set_actor_location(view, False, True)
        pawn.character_movement.stop_movement_immediately()
        pc.set_control_rotation(u.MathLibrary.find_look_at_rotation(view, pos))
        return

    if mode == "repeated_hunt":
        # Pick up to 2 Grassland deer sequentially and engage via rifle components
        if len(state["hunt_targets"]) < 2:
            chosen = next((a for a in grassland_deer if int(a["stable_id"]) not in state["hunt_targets"]), None)
            if chosen:
                active = next((a for a in grassland_deer if int(a["stable_id"]) in state["hunt_targets"]), None)
                if active is None:
                    state["hunt_targets"].append(int(chosen["stable_id"]))
        target_id = state["hunt_targets"][-1] if state["hunt_targets"] else None
        if not target_id:
            return
        target = capture_agent(world, target_id)
        if not target or target.get("hp", 0.0) <= 0.0 or not target.get("native_world_position"):
            return
        pos = u.Vector(*target["native_world_position"])
        view = pos + u.Vector(-550.0, 0.0, 96.0)
        pawn.set_actor_location(view, False, True)
        pawn.character_movement.stop_movement_immediately()
        camera = pawn.get_component_by_class(u.CameraComponent)
        aim_origin = camera.get_world_location() if camera else view
        pc.set_control_rotation(u.MathLibrary.find_look_at_rotation(aim_origin, pos + u.Vector(0.0, 0.0, 45.0)))
        avatar = pawn.get_component_by_class(u.EcoAbilityAvatarComponent)
        equipment = pawn.get_component_by_class(u.EcoEquipmentComponent)
        aim = pawn.get_component_by_class(u.EcoAimComponent)
        if avatar and equipment and aim and equipment.get_editor_property("weapon"):
            if not aim.get_editor_property("aiming"):
                avatar.release_configured_action(aim_action)
                avatar.press_configured_action(aim_action)
            if elapsed >= state["next_action"] and state["shots"] < 30:
                state["next_action"] = elapsed + 0.7
                avatar.release_configured_action(fire_action)
                avatar.press_configured_action(fire_action)
                state["shots"] += 1


def summarize_traits(traits):
    if not traits:
        return {}
    agents = traits.get("agents", [])
    births = sum(1 for a in agents if int(a.get("generation", 0)) > 0)
    by_species = Counter(a.get("species") for a in agents)
    by_gen = Counter(str(a.get("generation", 0)) for a in agents)
    by_origin = Counter(str(a.get("origin")) for a in agents)
    return {
        "completed_seconds": traits.get("completed_seconds"),
        "total_agents": len(agents),
        "species_counts": dict(by_species),
        "generation_counts": dict(by_gen),
        "origin_counts": dict(by_origin),
        "non_founder_count": births,
        "functional_traits": traits.get("functional_traits"),
    }


def finish(error=None):
    if state["done"]:
        return
    state["done"] = True
    state["error"] = error
    payload = {
        "map": MAP_PATH,
        "mode": mode,
        "seed": seed,
        "duration_target": duration,
        "error": error,
        "shots_sent": state["shots"],
        "hunt_targets": state["hunt_targets"],
        "checkpoint_slot": checkpoint_slot,
        "checkpoint_load_returned": state["checkpoint_load_returned"],
        "start_traits": summarize_traits(state["start_traits"]),
        "end_traits": summarize_traits(state["end_traits"]),
        "samples": state["samples"],
    }
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(payload, indent=2, ensure_ascii=False), encoding="utf-8")
    u.unregister_slate_post_tick_callback(handle)
    levels.editor_request_end_play()
    u.SystemLibrary.quit_editor()


def tick(_):
    try:
        if state["done"]:
            return
        timeout = max(240.0, duration + 180.0)
        if time.monotonic() - state["started"] > timeout:
            raise RuntimeError("Expansion island verification timed out")
        world = editor.get_game_world()
        if not world or MAP not in world.get_name():
            return
        runtime = u.GameplayStatics.get_actor_of_class(world, u.EcoCreatureIntegrationSpawner)
        if not runtime or not runtime.is_runtime_ready():
            return
        if state["start_traits"] is None:
            traits = capture_traits(runtime)
            if not traits or not traits.get("agents"):
                return
            if not any(a.get("species") == "Herbivore" and a.get("native_adopted") for a in traits["agents"]):
                return
            state["start_traits"] = traits
            state["world_start"] = u.GameplayStatics.get_time_seconds(world)
            u.SystemLibrary.execute_console_command(world, "eco.Inspection.GameplayReasons 1")

        if mode == "checkpoint_reject":
            if not checkpoint_slot:
                raise RuntimeError("checkpoint_reject requires -ExpansionCheckpointSlot=<slot>")
            state["checkpoint_load_returned"] = bool(runtime.load_ecosystem(checkpoint_slot))
            state["end_traits"] = capture_traits(runtime)
            state["samples"].append(read_snapshot(world, runtime, 0.0))
            finish(None if state["checkpoint_load_returned"] is False else "Expected checkpoint load rejection, but load succeeded")
            return

        if mode in ("dry", "rain") and not state["climate_applied"]:
            apply_climate(world, 0.0 if mode == "dry" else 0.75)
            state["climate_applied"] = True

        now = u.GameplayStatics.get_time_seconds(world)
        elapsed = now - state["world_start"]

        if mode in ("harmless_visit", "repeated_hunt"):
            drive_player_interaction(world, elapsed)

        if elapsed >= state["next_sample"]:
            state["samples"].append(read_snapshot(world, runtime, elapsed))
            state["next_sample"] = elapsed + 30.0

        if elapsed >= duration:
            state["end_traits"] = capture_traits(runtime)
            if not state["samples"] or state["samples"][-1]["elapsed"] < elapsed - 1.0:
                state["samples"].append(read_snapshot(world, runtime, elapsed))
            finish(None)
    except Exception:
        finish(traceback.format_exc())


handle = u.register_slate_post_tick_callback(tick)
if editor.get_editor_world().get_name() != MAP and not levels.load_level(MAP_PATH):
    finish(f"Could not open {MAP_PATH}")
else:
    levels.editor_request_begin_play()
