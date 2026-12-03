"""Place the editable experiment anchor in 1102. Existing placements are preserved."""
import unreal


MAP = "/Game/JWJ/1102_Integration_JWJ"
FOLDER = "TestRegion"
REGION_CLASS = "/Script/AdaptiveEcosystem.EcoDeerTestRegion"


def project_ground(world, point):
    result = unreal.EcoCreatureAnimationBuilder.project_placement_point(world, point)
    if isinstance(result, tuple):
        return next((v for v in result if isinstance(v, unreal.Vector)), None) if result[0] else None
    return result if isinstance(result, unreal.Vector) else None


def choose_center(world, regions):
    source = next((r for r in regions if str(r.region_id) == "JWJ_WildlifeTest"), None)
    if source is None:
        raise RuntimeError("1102 reference region JWJ_WildlifeTest not found")
    # Evaluate the footprint before authoring. No change to authored region bounds.
    origin = source.get_actor_location()
    for distance in (12000, 18000, 24000, 30000, 36000):
        for dx, dy in ((1, 1), (-1, 1), (1, -1), (-1, -1), (1, 0), (0, 1), (-1, 0), (0, -1)):
            site = origin + unreal.Vector(dx * distance, dy * distance, 0)
            overlaps = False
            for region in regions:
                center, extent = region.get_actor_bounds(False)
                if abs(center.x - site.x) <= extent.x + 4000 and abs(center.y - site.y) <= extent.y + 4000:
                    overlaps = True
                    break
            if overlaps:
                continue
            samples = [project_ground(world, site + unreal.Vector(x, y, 0))
                       for x in (-3500, 0, 3500) for y in (-3500, 0, 3500)]
            if all(p is not None for p in samples) and max(p.z for p in samples) - min(p.z for p in samples) < 1400:
                return samples[4] + unreal.Vector(0, 0, 300)
    raise RuntimeError("No isolated, grounded test footprint found; no package was modified")


def main():
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    cls = unreal.load_class(None, REGION_CLASS)
    if cls is None or not levels.load_level(MAP):
        raise RuntimeError("Build the experiment actor and load the 1102 map first")
    world = editor.get_editor_world()
    if world.get_path_name() != MAP + ".1102_Integration_JWJ":
        raise RuntimeError("Unexpected map")
    if not unreal.EcoCreatureAnimationBuilder.prepare_copied_world(world):
        raise RuntimeError("Unable to load World Partition actor descriptors")
    existing = actors.get_all_level_actors()
    matches = [a for a in existing if a.get_class() == cls]
    if len(matches) > 1:
        raise RuntimeError("Duplicate test region actors")
    if matches:
        actor = matches[0]
        if str(actor.get_folder_path()) != FOLDER:
            raise RuntimeError("Existing test region is outside TestRegion")
    else:
        regions = [a for a in existing if isinstance(a, unreal.EcologyRegion)]
        actor = actors.spawn_actor_from_class(cls, choose_center(world, regions))
        if actor is None:
            raise RuntimeError("Cannot create experiment actor")
        actor.modify()
        actor.set_actor_label(FOLDER)
        actor.set_folder_path(FOLDER)
        actor.set_editor_property("is_spatially_loaded", False)
        if not levels.save_current_level():
            raise RuntimeError("1102 save failed")
    unreal.log("DEER_TEST_REGION_READY {} {}".format(actor.get_path_name(), actor.get_actor_location()))


main()
