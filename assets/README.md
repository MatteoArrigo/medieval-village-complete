# Assets

| Folder | Contents |
|---|---|
| `models/`, `textures/` (except below) | The original village: buildings, props, characters, terrain, water, sky |
| `models/showcase/<asset>/` | The showcase assets (the festival yard north of the village): `<asset>.gltf` + `.bin`, `textures/`, `import.json` |
| `textures/showcase/` | Texture sets: terrain detail layers, plinth stone, banner linen, and sets kept for later work (floors, water bed, cliffs) |
| `textures/skybox/hdr/` | HDR skies (day, sunset, night), for the HDR and image-based lighting work |
| `textures/particles/` | Particle sprites (smoke, sparks, flames), for the particle work |
| `scene.json` | The scene; the showcase entries have ids starting with `sc_` |

## How the showcase assets were converted

They come from Poly Haven, Sketchfab and Kenney, converted offline for this engine:
- every node transform baked into the vertices, scaled to metres, Y up; meshes grouped into objects with the pivot at the bottom center (`import.json` keeps each object's size and its position in the source file);
- heavy meshes simplified (meshoptimizer), MikkTSpace tangents generated for every mesh;
- metallic-roughness materials converted per texel to the engine's specular-glossiness inputs: `albedo = baseColor * (1 - metallic)`, `specGloss = (mix(0.04, baseColor, metallic), 1 - roughness)`, plus normal and occlusion maps; textures at 2048 px for close-up objects, 1024 or 512 otherwise;
- the chest and the bellows keep their node hierarchy, skins and animation clip (played by the `animation` component);
- the banners got new UVs and our own cloth designs (colors, borders and motifs printed on Poly Haven's "Rough Linen" weave), replacing their original heraldry;
- the statue's plinth and the armor stand are simple generated boxes.

Big binaries (`.png`, `.jpg`, `.bin`, `.hdr`) are stored with Git LFS (see `.gitattributes`).

## Credits

### In this repository

| Asset | Author | License | Source |
|---|---|---|---|
| ASTRAVYNE // The Ivory Bloodlancer | 6 (https://sketchfab.com/Atahan3D) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/astravyne-the-ivory-bloodlancer-863f8e92d32f423d9d5e0c66fbce3dc8 |
| Aerial Grass Rock | Poly Haven | CC0 | https://polyhaven.com/a/aerial_grass_rock |
| Banners | MrPhyshy (https://sketchfab.com/mrphyshy) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/banners-623f8ff6a77a4c81aab168fbdea1be6e |
| Bell | jQueary (https://sketchfab.com/jqueary1991) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/bell-897bc8230df54a1cad474492771880d8 |
| Birch tree | evolveduk (https://sketchfab.com/evolveduk) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/birch-tree-aa842dffd9654d33b8b91170ce83c172 |
| Blacksmithing tools | Chenchanchong (https://sketchfab.com/Chenchanchong) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/blacksmithing-tools-386d175c18f04f2a823c859b9020e164 |
| Boulder 01 | Poly Haven | CC0 | https://polyhaven.com/a/boulder_01 |
| Brass Candleholders | Poly Haven | CC0 | https://polyhaven.com/a/brass_candleholders |
| Brown Mud 03 | Poly Haven | CC0 | https://polyhaven.com/a/brown_mud_03 |
| Brown Mud Leaves 01 | Poly Haven | CC0 | https://polyhaven.com/a/brown_mud_leaves_01 |
| Cauldron | Virtual Museums of Małopolska (https://sketchfab.com/WirtualneMuzeaMalopolski) | CC0-1.0 (http://creativecommons.org/publicdomain/zero/1.0/) | https://sketchfab.com/3d-models/cauldron-a66727c1d9a04015968dfec724440b6d |
| Coast Sand Rocks 02 | Poly Haven | CC0 | https://polyhaven.com/a/coast_sand_rocks_02 |
| Dandelion 01 | Poly Haven | CC0 | https://polyhaven.com/a/dandelion_01 |
| Dry Branches Medium 01 | Poly Haven | CC0 | https://polyhaven.com/a/dry_branches_medium_01 |
| Dry Firewood | DigitalSouls (https://sketchfab.com/DigitalSouls) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/dry-firewood-01edee22484048ff94c64e404e20771b |
| Dry River Pebbles | Poly Haven | CC0 | https://polyhaven.com/a/dry_river_pebbles |
| Forrest Ground 01 | Poly Haven | CC0 | https://polyhaven.com/a/forrest_ground_01 |
| Leafy Grass | Poly Haven | CC0 | https://polyhaven.com/a/leafy_grass |
| Marble Cliff 03 | Poly Haven | CC0 | https://polyhaven.com/a/marble_cliff_03 |
| Medieval Blacksmith Bellows | TomasKiniulis (https://sketchfab.com/TomasKiniulis) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/medieval-blacksmith-bellows-b9eaf7057b194e36b73da1f49cf49886 |
| Medieval Cart | Asylum Nox (https://sketchfab.com/peter.pottiez) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/medieval-cart-5dedd347d77943729475486f0d1d05e8 |
| Medieval Chest | Nillusion (https://sketchfab.com/Nillusion) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/medieval-chest-e84b6208cbb148ab9a32d6c52897dad1 |
| Medieval Market Asset Pack | vmatthew (https://sketchfab.com/vmatthew) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/medieval-market-asset-pack-006ffc4ac5f34a1782f567b07e6605f2 |
| Medieval table and bench | ASHISH (https://sketchfab.com/3dmodelsmith) | CC-BY-SA-4.0 (http://creativecommons.org/licenses/by-sa/4.0/) | https://sketchfab.com/3d-models/medieval-table-and-bench-b188727bc9b34fe4b1a799ca340f5ee9 |
| Mossy Rock | Poly Haven | CC0 | https://polyhaven.com/a/mossy_rock |
| Patterned Cobblestone 02 | Poly Haven | CC0 | https://polyhaven.com/a/patterned_cobblestone_02 |
| Pine Tree | evolveduk (https://sketchfab.com/evolveduk) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/pine-tree-d45218a3fab349e5b1de040f29e7b6f9 |
| Realistic Blacksmith Anvil | olahamieholahamieholahamieh (https://sketchfab.com/olahamieholahamieholahamieh) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/realistic-blacksmith-anvil-9cc130d3ac6f43809d119ceb6b1227c0 |
| Rough Linen | Poly Haven | CC0 | https://polyhaven.com/a/rough_linen |
| Stone Fire Pit | Poly Haven | CC0 | https://polyhaven.com/a/stone_fire_pit |
| Viking Lantern | RafaelB (https://sketchfab.com/RafaelB) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/viking-lantern-66bc526659434ad891b61167feb4d5a4 |
| Wooden Lantern 01 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_lantern_01 |
| Pizzo Pernice Puresky, Industrial Sunset Puresky, Rogland Clear Night | Poly Haven | CC0 | https://polyhaven.com/hdris |
| Particle Pack | Kenney | CC0 | https://kenney.nl/assets/particle-pack |

### Used in the renders, not in this repository

Their license (Sketchfab Standard) does not allow redistributing them. Download them from the source; once converted they go in `assets/models/local/`, with their scene entries in `assets/scene.local.json` (both git-ignored). The game runs without them.

| Asset | Author | License | Source |
|---|---|---|---|
| Female Armor Model | Alixyz (https://sketchfab.com/ali_kh23) | SKETCHFAB Standard (https://sketchfab.com/licenses) | https://sketchfab.com/3d-models/female-armor-model-8bb9b4b888c34ab9966ba099d6745192 |
| Nordic helmet | Mysanthrope (https://sketchfab.com/Mysanthrope) | SKETCHFAB Standard (https://sketchfab.com/licenses) | https://sketchfab.com/3d-models/nordic-helmet-3bbd3c5727f44280930829e3debf6303 |
