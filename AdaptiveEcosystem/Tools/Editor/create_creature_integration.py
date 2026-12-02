"""Editor-only generation of reusable animal representation and Mass assets.
Never called by the game. This tool only writes assets under Creatures/Integrated.
"""
import json
import os
import sys
import unreal

sys.path.insert(0, os.path.dirname(__file__))
from configure_creature_locomotion import configure

ROOT = "/Game/Creatures/Integrated"
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()


def load(path):
    asset = unreal.load_asset(path)
    if not asset:
        raise RuntimeError("Missing required asset: " + path)
    return asset


def bp(name, parent, defaults):
    path = ROOT + "/" + name
    asset = unreal.load_asset(path)
    if not asset:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", unreal.load_class(None, "/Script/AdaptiveEcosystem." + parent))
        asset = TOOLS.create_asset(name, ROOT, unreal.Blueprint, factory)
    unreal.BlueprintEditorLibrary.compile_blueprint(asset)
    cls = unreal.BlueprintEditorLibrary.generated_class(asset)
    if not cls:
        raise RuntimeError("Blueprint compilation failed: " + path)
    cdo = unreal.get_default_object(cls)
    for key, value in defaults.items():
        cdo.set_editor_property(key, value)
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError("Asset save failed: " + path)
    return cls


def animal(kind, mesh, folder, prefix, parent):
    idle = load(folder + "/" + prefix + "_IdleBreathe")
    walk = load(folder + "/" + prefix + "_Walk")
    run = load(folder + "/" + prefix + "_Run")
    name = "BS_Eco" + kind
    blend = unreal.load_asset(ROOT + "/" + name)
    if not blend:
        factory = unreal.BlendSpaceFactory1D()
        factory.set_editor_property("target_skeleton", idle.get_editor_property("skeleton"))
        blend = TOOLS.create_asset(name, ROOT, unreal.BlendSpace1D, factory)
    if not blend or not unreal.EcoCreatureBlendSpaceLibrary.configure_locomotion(blend, idle, walk, run, 300.0, 900.0):
        raise RuntimeError("Blend Space sample/skeleton/root-motion validation failed: " + kind)
    unreal.EditorAssetLibrary.save_loaded_asset(blend, only_if_is_dirty=False)
    cls = bp("BP_Eco" + kind, parent, {
        "visual_mesh": load(mesh), "locomotion_blend_space": blend,
        "death_animation": load(folder + "/" + prefix + "_Death"),
        "mesh_rotation": unreal.Rotator(pitch=0, yaw=-90, roll=0),
        "mesh_forward_axis": unreal.Vector(0, 1, 0),
    })
    configure(kind, load(ROOT + "/BP_Eco" + kind))
    name = "DA_Eco" + kind
    config = unreal.load_asset(ROOT + "/" + name)
    if not config:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.EcoCreatureEntityConfig)
        config = TOOLS.create_asset(name, ROOT, unreal.EcoCreatureEntityConfig, factory)
        config.configure_creature(kind == "Wolf")
        unreal.EditorAssetLibrary.save_loaded_asset(config, only_if_is_dirty=False)
    return cls, config


def generate():
    deer, deer_config = animal("Deer", "/Game/AnimalVarietyPack/DeerStagAndDoe/Meshes/SK_DeerStag",
        "/Game/AnimalVarietyPack/DeerStagAndDoe/Animations", "ANIM_DeerStag", "EcoHerbivoreRepresentation")
    wolf, wolf_config = animal("Wolf", "/Game/AnimalVarietyPack/Wolf/Meshes/SK_Wolf",
        "/Game/AnimalVarietyPack/Wolf/Animations", "ANIM_Wolf", "EcoWolfRepresentation")
    group_a = unreal.EcoCreatureSpawnGroup()
    group_a.set_editor_property("region_id", "Forest_A")
    group_a.set_editor_property("herbivores", 8)
    group_a.set_editor_property("wolves", 1)
    group_b = unreal.EcoCreatureSpawnGroup()
    group_b.set_editor_property("region_id", "Forest_B")
    group_b.set_editor_property("herbivores", 4)
    group_b.set_editor_property("wolves", 1)
    coordinator = bp("BP_EcoCreatureIntegration", "EcoCreatureIntegrationSpawner", {
        "herbivore_config": deer_config, "wolf_config": wolf_config,
        "herbivore_actor_class": deer, "wolf_actor_class": wolf,
        "groups": [group_a, group_b], "day_seconds": 30.0, "night_seconds": 30.0,
    })
    manifest = {
        "coordinator_bp": coordinator.get_path_name(),
        "deer_bp": deer.get_path_name(),
        "wolf_bp": wolf.get_path_name(),
        "herbivore_config": deer_config.get_path_name(),
        "wolf_config": wolf_config.get_path_name(),
        "blend_spaces": [ROOT + "/BS_EcoDeer_Turning", ROOT + "/BS_EcoWolf_Turning"],
    }
    out = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "CreatureIntegrationAssets.json")
    with open(out, "w", encoding="utf-8") as stream:
        json.dump(manifest, stream, indent=2)
    unreal.log("CREATURE_INTEGRATION_ASSETS_OK " + json.dumps(manifest))


try:
    generate()
finally:
    unreal.SystemLibrary.quit_editor()
