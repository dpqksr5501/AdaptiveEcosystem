"""Record actual presentation movement and rig pose in the expanded island PIE session."""

import json
import re
import time
import traceback
from pathlib import Path

import unreal as ue


MAP = "LV_IslandExpansion_WP"
MAP_PATH = f"/Game/Map/{MAP}"
editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
command_line = ue.SystemLibrary.get_command_line()
match = re.search(r'-EcoMotionAudit=(?:"([^"]+)"|(\S+))', command_line)
if not match:
    raise RuntimeError("Specify -EcoMotionAudit=<absolute JSON path>")
output = Path(next(value for value in match.groups() if value))
duration_match = re.search(r"-EcoMotionSeconds=(\d+)", command_line)
duration = int(duration_match.group(1)) if duration_match else 28
records = []
rigs = {}
authority = None
started = time.monotonic()
sample_time = -1.0
world_start = None


def vec(value):
    return [round(value.x, 3), round(value.y, 3), round(value.z, 3)]


def sample(world, now):
    global authority
    if authority is None:
        runtime = ue.GameplayStatics.get_actor_of_class(world, ue.EcoCreatureIntegrationSpawner)
        raw = runtime.capture_population_traits() if runtime else None
        if raw:
            authority = json.loads(raw)
    actors = ue.GameplayStatics.get_all_actors_of_class(world, ue.EcoCreatureRepresentationActor)
    for actor in actors:
        visual = actor.get_editor_property("visual_state")
        ident = visual.get_editor_property("stable_agent_id")
        if ident <= 0 or not visual.get_editor_property("alive"):
            continue
        mesh = actor.get_editor_property("creature_mesh")
        anim = mesh.get_anim_instance()
        profile = actor.get_editor_property("animation_profile")
        species = str(visual.get_editor_property("species_id"))
        demo = actor.get_name().startswith("EcoR10_")
        rig_key = (species, demo)
        if rig_key not in rigs:
            bones = [str(mesh.get_bone_name(i)) for i in range(mesh.get_num_bones())]
            limbs = [b for b in bones if re.search(r"foot|toe|hoof|shin|calf|forearm|tail|flipper|wing|fin", b, re.I)]
            tracked = [str(b) for b in profile.get_editor_property("foot_bones")] if profile else []
            rigs[rig_key] = tracked or limbs[:8] or bones[1::max(1, len(bones) // 8)][:8]
        rendered = mesh.was_recently_rendered(0.25)
        local = []
        if rendered and isinstance(anim, ue.EcoCreatureAnimInstance):
            transform = mesh.get_world_transform()
            for bone in rigs[rig_key]:
                if mesh.does_socket_exist(bone):
                    local.append(vec(ue.MathLibrary.inverse_transform_location(transform, mesh.get_socket_location(bone))))
        records.append({
            "t": round(now, 4), "id": ident, "species": species, "demo": demo,
            "position": vec(actor.get_actor_location()), "velocity": vec(visual.get_editor_property("velocity")),
            "yaw": round(actor.get_actor_rotation().yaw, 3), "rendered": rendered,
            "activity": str(visual.get_editor_property("activity")),
            "anim_class": anim.get_class().get_name() if anim else None,
            "pose": anim.get_editor_property("animation_index") if isinstance(anim, ue.EcoCreatureAnimInstance) else None,
            "gait_speed": round(anim.get_editor_property("speed_cm_per_second"), 3) if isinstance(anim, ue.EcoCreatureAnimInstance) else None,
            "body_development": actor.get_visual_body_development(),
            "limbs": local,
        })


def finish(error=None):
    output.parent.mkdir(parents=True, exist_ok=True)
    result = {"map": MAP, "error": error, "authority_traits": authority, "samples": records}
    output.write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")
    ue.unregister_slate_post_tick_callback(handle)
    levels.editor_request_end_play()
    ue.SystemLibrary.quit_editor()


def tick(_):
    global sample_time, world_start
    try:
        if time.monotonic() - started > 380:
            raise RuntimeError("Expanded island PIE audit timed out")
        world = editor.get_game_world()
        if not world or MAP not in world.get_name():
            return
        now = ue.GameplayStatics.get_time_seconds(world)
        if world_start is None:
            world_start = now
        if now - world_start >= duration:
            finish()
        elif now - sample_time >= 0.075:
            sample(world, now)
            sample_time = now
    except Exception:
        finish(traceback.format_exc())


handle = ue.register_slate_post_tick_callback(tick)
if editor.get_editor_world().get_name() != MAP and not levels.load_level(MAP_PATH):
    finish(f"Could not open {MAP_PATH}")
else:
    levels.editor_request_begin_play()
