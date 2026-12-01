"""Editor-only asset generation. Never used by the game or PPO inference.
Existing Blueprint defaults are reused. This tool only creates Blueprint assets.
Run using UnrealEditor-Cmd -EnablePlugins=PythonScriptPlugin,EditorScriptingUtilities
  -ExecutePythonScript=<absolute path> -unattended -NullRHI.
"""
import json
import os
import unreal

ROOT = "/Game/Creatures/Demo"


def blueprint(name, parent_path, defaults=None):
    path = ROOT + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.EditorAssetLibrary.load_asset(path)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.load_class(None, parent_path))
    bp = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT, unreal.Blueprint, factory)
    if not bp:
        raise RuntimeError("Could not create " + path)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    cls = unreal.BlueprintEditorLibrary.generated_class(bp)
    cdo = unreal.get_default_object(cls)
    for key, value in (defaults or {}).items():
        cdo.set_editor_property(key, value)
    if not unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False):
        raise RuntimeError("Could not save " + path)
    return bp


def generate():
    wolf = blueprint("BP_EcoWolf", "/Script/AdaptiveEcosystem.EcoWolfRepresentation")
    herb = blueprint("BP_EcoHerbivore", "/Script/AdaptiveEcosystem.EcoHerbivoreRepresentation")
    wolf_class = unreal.BlueprintEditorLibrary.generated_class(wolf)
    herb_class = unreal.BlueprintEditorLibrary.generated_class(herb)
    demo = blueprint("BP_EcoCreatureDemoSpawner", "/Script/AdaptiveEcosystem.EcoCreatureDemoSpawner", {
        "wolf_actor_class": wolf_class, "herbivore_actor_class": herb_class,
        "herbivore_count": 8, "predator_count": 1, "spawn_radius": 2500.0,
    })
    checks = {}
    for asset in (wolf, herb, demo):
        cls = unreal.BlueprintEditorLibrary.generated_class(asset)
        if not cls:
            raise RuntimeError("Blueprint has no generated class: " + asset.get_path_name())
        checks[asset.get_path_name()] = cls.get_path_name()
    saved = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    out = os.path.join(saved, "CreatureDemoAssets.json")
    with open(out, "w", encoding="utf-8") as stream:
        json.dump(checks, stream, indent=2, ensure_ascii=False)
    unreal.log("CREATURE_DEMO_ASSETS_OK " + json.dumps(checks))


try:
    generate()
finally:
    unreal.SystemLibrary.quit_editor()
