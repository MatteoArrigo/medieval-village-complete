"""
Converts a scene file from the old format (instances grouped by technique, separate characters and
interactables lists) to the data-driven format used by the engine since v2:

  assetfiles, textures   unchanged
  models                 + optional default "material"
  materials              NEW: technique + named texture slots + named parameters
  entities               NEW: flat list; each entity = id + transform + components
                          (render, collider, light, interactable, rotator, character, player)

Usage:  python script/migrate_scene_v2.py assets/scene_v1.json assets/scene.json

The conversion reproduces exactly what the old loader did (same materials, same parameter values,
same order of the objects), so the converted scene renders identically.
"""
import json
import sys
from collections import OrderedDict

# Texture slots of each technique, in the order of the old positional texture lists
TEXTURE_SLOTS = {
    "CharCookTorrance": ["albedo"],
    "CharPBR": ["diffuse", "normal", "specular"],
    "SkyBox": ["sky0", "sky1", "sky2", "sky3"],
    "Terrain": ["mask", "mainAlbedo", "mainNormal", "mainSpecGloss",
                "detailAlbedo", "detailNormal", "detailSpecGloss", "ao", "aoHighPass"],
    "Water": ["normal0", "normal1", "env0", "env1", "env2", "env3"],
    "Grass": ["albedo", "normal"],
    "Buildings": ["albedo", "normal", "specGloss", "ao"],
    "Props": ["albedo", "normal", "specGloss", "ao"],
    "Torches": ["flame"],
}

# Parameters each technique uses. The old loader packed the instance values into two generic
# factors with these priority rules (Scene::init):
#   factor1 = glossinessFactor | metallicFactor | maskBlendFactor | 0.5
#   factor2 = aoFactor | roughnessFactor | tilingFactor | 0.5
# plus diffuseFactor (default 1,1,1) and specularFactor (default 1,1,1).
PARAMS = {
    "Buildings": {"diffuseFactor": "diffuse", "specularFactor": "specular",
                  "glossinessFactor": "f1", "aoFactor": "f2"},
    "Props":     {"diffuseFactor": "diffuse", "specularFactor": "specular",
                  "glossinessFactor": "f1", "aoFactor": "f2"},
    "Terrain":   {"maskBlendFactor": "f1", "tilingFactor": "f2"},
    "CharPBR":   {"metallicFactor": "f1", "roughnessFactor": "f2"},
}


def old_factor1(e):
    for k in ("glossinessFactor", "metallicFactor", "maskBlendFactor"):
        if k in e:
            return e[k]
    return 0.5


def old_factor2(e):
    for k in ("aoFactor", "roughnessFactor", "tilingFactor"):
        if k in e:
            return e[k]
    return 0.5


def material_params(technique, e):
    params = OrderedDict()
    for name, src in PARAMS.get(technique, {}).items():
        if src == "diffuse":
            params[name] = list(e.get("diffuseFactor", [1.0, 1.0, 1.0]))[:3]
        elif src == "specular":
            params[name] = list(e.get("specularFactor", [1.0, 1.0, 1.0]))[:3]
        elif src == "f1":
            params[name] = old_factor1(e)
        else:
            params[name] = old_factor2(e)
    return params


TRANSFORM_KEYS = ("transform", "translate", "eulerAngles", "quaternion", "scale")

# Texture ids misspelled in the old file. The old loader silently replaced unknown texture ids with the
# first texture of the list (a Perlin noise image); the new loader rejects them.
TEXTURE_FIXES = {"build_tower_01_SG": "build_tower_01_sg", "whilte": "white"}


def migrate(old):
    new = OrderedDict()
    new["assetfiles"] = old["assetfiles"]
    new["textures"] = old["textures"]

    # ---- materials: one per distinct (technique, textures, parameters)
    materials = OrderedDict()           # key -> material dict
    material_of_instance = {}           # position of the instance in the old file -> material id
    # (by position, not by id: the old files contain duplicated ids)
    used_names = set()
    pos = 0
    for group in old["instances"]:
        tech = group["technique"]
        for e in group["elements"]:
            e["texture"] = [TEXTURE_FIXES.get(t, t) for t in e["texture"]]
            slots = TEXTURE_SLOTS[tech]
            if len(e["texture"]) != len(slots):
                raise SystemExit(f"{e['id']}: {len(e['texture'])} textures, technique {tech} expects {len(slots)}")
            params = material_params(tech, e)
            key = json.dumps([tech, e["texture"], params])
            if key not in materials:
                base = f"{tech}:{e['texture'][0]}"
                name, n = base, 1
                while name in used_names:
                    n += 1
                    name = f"{base}#{n}"
                used_names.add(name)
                m = OrderedDict([("id", name), ("technique", tech),
                                 ("textures", OrderedDict(zip(slots, e["texture"])))])
                if params:
                    m["params"] = params
                materials[key] = m
            material_of_instance[pos] = materials[key]["id"]
            pos += 1
    new_materials = list(materials.values())

    # ---- models: default material = the material used by all of their instances (if unique)
    mats_per_model = {}
    pos = 0
    for group in old["instances"]:
        for e in group["elements"]:
            mats_per_model.setdefault(e["model"], set()).add(material_of_instance[pos])
            pos += 1
    new_models = []
    for m in old["models"]:
        m = OrderedDict(m)
        used = mats_per_model.get(m["id"], set())
        if len(used) == 1:
            m["material"] = next(iter(used))
        new_models.append(m)
    new["models"] = new_models
    new["materials"] = new_materials

    # ---- entities, in the same order as the old instances
    # The old files contain duplicated instance ids (the generator restarted the numbering for every
    # exported file). Entity ids must be unique: the LAST occurrence keeps the id (the old loader's
    # id lookup returned the last one), the previous ones get a "#n" suffix.
    total = {}
    for group in old["instances"]:
        for e in group["elements"]:
            total[e["id"]] = total.get(e["id"], 0) + 1
    seen = {}
    pos = 0
    entities = OrderedDict()
    for group in old["instances"]:
        for e in group["elements"]:
            seen[e["id"]] = seen.get(e["id"], 0) + 1
            eid = e["id"] if seen[e["id"]] == total[e["id"]] else f"{e['id']}#{seen[e['id']]}"
            ent = OrderedDict([("id", eid)])
            for k in TRANSFORM_KEYS:
                if k in e:
                    ent[k] = e[k]
            render = OrderedDict([("model", e["model"])])
            mat = material_of_instance[pos]
            pos += 1
            if len(mats_per_model[e["model"]]) > 1:
                render["material"] = mat
            ent["render"] = render
            if e.get("physics", False):
                ent["collider"] = OrderedDict([("shape", "mesh")])
            entities[eid] = ent

    for e in old.get("instances_no_visible", []):
        ent = OrderedDict([("id", e["id"])])
        for k in TRANSFORM_KEYS:
            if k in e:
                ent[k] = e[k]
        ent["collider"] = OrderedDict([("shape", "mesh"), ("model", e["model"])])
        entities[e["id"]] = ent

    # ---- characters: a "character" component on the entity of their (first) instance
    for c in old["characters"]:
        inst = [i for i in c["instanceIds"] if i in entities]
        if not inst:
            print(f"Character '{c['name']}' has no instances in the scene: dropped")
            continue
        if len(inst) > 1:
            raise SystemExit(f"Character {c['name']} with several instances: merge them manually")
        ent = entities[inst[0]]
        comp = OrderedDict([("name", c["name"]),
                            ("animations", c["animList"]),
                            ("segments", c["startEndFrames"]),
                            ("states", c["charStates"]),
                            ("baseTrack", c["BaseTrackName"])])
        if c.get("dialogues"):
            comp["dialogues"] = c["dialogues"]
        ent["character"] = comp
        if c is old["characters"][0]:
            # the first character of the old format was the player; its spawn point was hard-coded
            ent["translate"] = [30.0, 10.0, 15.0]
            ent.pop("eulerAngles", None)
            ent["player"] = OrderedDict()

    # ---- interactables
    for it in old["interactables"]:
        iid = it["id"]
        targets = it.get("instances", [])
        if iid.startswith("torch_fire"):
            # torch: light + interaction on the entity of the torch pin
            pin = entities[targets[0]]
            off = [a - b for a, b in zip(it["pos"], pin["translate"])]
            pin["active"] = False
            pin["light"] = OrderedDict([("color", [5.0, 0.4, 0.3]), ("offset", off),
                                        ("flicker", True), ("nightAuto", True)])
            pin["interactable"] = OrderedDict([("label", it["label"]), ("action", "toggle"),
                                               ("offset", off)])
        elif iid.startswith("crane_wheel"):
            for t in targets:
                entities[t]["rotator"] = OrderedDict([("axis", [0, 0, 1]), ("speed", 30.0)])
            entities[iid] = OrderedDict([("id", iid), ("translate", it["pos"]),
                                         ("interactable", OrderedDict([("label", it["label"]),
                                                                       ("action", "toggle"),
                                                                       ("targets", targets)]))])
        else:
            raise SystemExit(f"Unknown interactable kind: {iid}")

    new["entities"] = list(entities.values())
    return new


def compact_dump(obj, f):
    """One entity / material / model per line: readable and diff-friendly"""
    f.write("{\n")
    keys = list(obj.keys())
    for i, k in enumerate(keys):
        f.write(f'  "{k}": [\n')
        items = obj[k]
        for j, it in enumerate(items):
            f.write("    " + json.dumps(it) + ("," if j < len(items) - 1 else "") + "\n")
        f.write("  ]" + ("," if i < len(keys) - 1 else "") + "\n")
    f.write("}\n")


if __name__ == "__main__":
    src, dst = sys.argv[1], sys.argv[2]
    old = json.load(open(src))
    new = migrate(old)
    with open(dst, "w") as f:
        compact_dump(new, f)
    print(f"{len(new['materials'])} materials, {len(new['entities'])} entities written to {dst}")
