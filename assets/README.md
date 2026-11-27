# Assets

| Folder | Contents |
|---|---|
| `models/`, `textures/` (except below) | The original village: buildings, props, characters, terrain, water, sky |
| `models/showcase/<asset>/` | The showcase assets (the festival yard north of the village): `<asset>.gltf` + `.bin`, `textures/`, `import.json` |
| `textures/showcase/` | Texture sets: terrain detail layers, plinth stone, banner linen, and sets kept for later work (floors, water bed, cliffs) |
| `textures/skybox/` | The skies: `*.hdr` radiance maps (day, sunset, moonlit night, dark night) drawn by the HDR pipeline; `*.jpg` the original 8-bit skyboxes, used by the versions before it |
| `textures/particles/` | Particle sprites (smoke, sparks, flames), for the particle work |
| `scene.json` | The scene; the showcase entries have ids starting with `sc_` |

## How the showcase assets were converted

They come from Poly Haven, Sketchfab and Kenney, converted offline for this engine:
- every node transform baked into the vertices, scaled to metres, Y up; meshes grouped into objects with the pivot at the bottom center (`import.json` keeps each object's size and its position in the source file);
- heavy meshes simplified (meshoptimizer), MikkTSpace tangents generated for every mesh;
- metallic-roughness materials converted per texel to the engine's specular-glossiness inputs: `albedo = baseColor * (1 - metallic)`, `specGloss = (mix(0.04, baseColor, metallic), 1 - roughness)`, plus normal and occlusion maps; textures at 2048 px for close-up objects, 1024 or 512 otherwise; then corrected to physically plausible values (below);
- the chest and the bellows keep their node hierarchy, skins and animation clip (played by the `animation` component);
- the banners got new UVs and our own cloth designs (colors, borders and motifs printed on Poly Haven's "Rough Linen" weave), replacing their original heraldry;
- the statue's plinth and the armor stand are simple generated boxes;
- the festival yard's ground is levelled (`models/Terrain.gltf`): a 1 m grid mesh, `terrain_yard_floor`, flat inside the yard and blending into the original terrain at the walls and at the village's rampart, with the original surfaces moved below it (the yard's instance of the far terrain uses its own copy of that mesh, `terrain_far_yard`). Every object stands on it by its real mesh: none floats, none is sunk.

## How the characters were made

The player (Paladin), the guards (Viking), the knights (Dark Knight) and the two women of the feast are Sketchfab and Fab downloads re-rigged with Mixamo's auto-rigger, with the animation clips of the village's original characters:
- `script/assets/mixamo_prep.py` (Blender): the downloaded rig removed (rest pose kept), weapons and transparent eye films dropped, one mesh in metres, feet at the origin; exported as an FBX for Mixamo;
- Mixamo: auto-rigged (markers on chin, wrists, elbows, knees, groin), downloaded with skin, in T-pose;
- `script/assets/mixamo_post.py` (Blender): the faces' materials back (Mixamo keeps only the slots), the skin weights fixed where the auto-rigger failed (the Dark Knight's robe follows the hips and swings with the thighs instead of tearing between the legs; the Viking's trousers, greaves and tassets take the weights of the leg skin under them), the original PBR materials rebuilt, at most 4 weights per vertex; exported as glTF;
- `script/assets/retarget.py`: the clips of the original characters (`assets/models/Characters/`: walking, running, jumping, breathing idle; the guards' idles, salute, crying, fighting; the knight's idle and talking; the peasant girl's standing idle and talking for the women) copied onto the new skeletons by bone name;
- `import.mjs` (mode `animated`, `keepNodeNames` for the CharacterSystem's `mixamorig:` joints), then `script/assets/characters_scene.py`: one glTF per clip for the characters of the CharacterSystem (`<id>__<clip>.gltf`, sharing the `.bin`), and the scene entries.

Their hair, beards and cut-out cloth use `CharPBRTwoSided` (skinned, both faces drawn).

## Physically plausible material values

Every lit material's textures hold values that real materials have, whatever the renderer does with them. The textures do not compensate for missing renderer features: a metal has no diffuse color even while the engine has no environment reflections, and it looks dark where no highlight falls until it does. `script/assets/pbr_fix.mjs` (rules in `pbr_fix.json`, run after `import.mjs`) corrected the textures in place:

- **metals**: diffuse albedo 0; F0 the metal's color at a real reflectance: iron 0.56–0.70, brass, bronze and copper keep their hue at 0.52 and above (the sources' metals were often authored dark, F0 0.07–0.4, a range no metal has);
- **dielectrics**: F0 0.02–0.06 (0.04 where it was outside: the original village's legacy "specular intensity" maps gave wood F0 0.25–0.4, some sources 0.002); diffuse albedo 0.03–0.9: textures darker than real materials (down to 0.004) have their darks lifted by a curve that keeps their bright end and their pattern;
- **half metals** (F0 0.08–0.5) are resolved into one or the other: objects whose parts are each one material (weapons, goblets, anvil, armor) decide per UV island, by the majority of their source's metallic, so a noisy metallic map does not speckle them;
- sources that painted their metal as non-metal got it back: the Viking's armor plates (by UV island: grey and bright), the market wheel's iron, the beard rings; the cuirass is steel (its rust texture had no metal at all), with a lower roughness;
- the roughness is the source's, except where it was a mirror (the bell: at least 0.2) or 1 on armor plates authored without one (at most 0.55).

`pbr_fix.mjs --validate` measures every texture pair at its own resolution, on the texels its meshes sample, with the classes of the validation view (lighting view 8). After the correction: 0.01% half-metal texels, 0.01% metals with a diffuse color, 0.7% dielectric albedo below 0.03 (the clear glass of the wooden lantern, which has none). The validation view can still show magenta where metal and non-metal meet at a distance: texture filtering mixes their values, as it should.

In `scene.json`: the vegetation albedos and the terrain's main albedo are sRGB images (format `C`, they were read as linear values, 2–3 times too bright), and the terrain materials have no factors that undo their textures (they had `diffuseFactor` 0.5 and `specularFactor` 0.05: a ground F0 of 0.002).

## Credits

### In this repository

| Asset | Author | License | Source |
|---|---|---|---|
| (Game Ready Free) Bread Loaf / Буханка хлеба | Igrodev CG (https://sketchfab.com/Igrodev) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/game-ready-free-bread-loaf-daf4801f72ae4f9eba9c338afbbb2926 |
| Aerial Grass Rock | Poly Haven | CC0 | https://polyhaven.com/a/aerial_grass_rock |
| Antique Estoc | Poly Haven | CC0 | https://polyhaven.com/a/antique_estoc |
| Apple 01 | Poly Haven | CC0 | https://polyhaven.com/a/food_apple_01 |
| Asian Pears 01 | Poly Haven | CC0 | https://polyhaven.com/a/food_pears_asian_01 |
| ASTRAVYNE // The Ivory Bloodlancer | 6 (https://sketchfab.com/Atahan3D) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/astravyne-the-ivory-bloodlancer-863f8e92d32f423d9d5e0c66fbce3dc8 |
| Banners | MrPhyshy (https://sketchfab.com/mrphyshy) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/banners-623f8ff6a77a4c81aab168fbdea1be6e |
| Bell | jQueary (https://sketchfab.com/jqueary1991) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/bell-897bc8230df54a1cad474492771880d8 |
| Birch tree | evolveduk (https://sketchfab.com/evolveduk) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/birch-tree-aa842dffd9654d33b8b91170ce83c172 |
| Blacksmithing tools | Chenchanchong (https://sketchfab.com/Chenchanchong) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/blacksmithing-tools-386d175c18f04f2a823c859b9020e164 |
| Boulder 01 | Poly Haven | CC0 | https://polyhaven.com/a/boulder_01 |
| Brass Candleholders | Poly Haven | CC0 | https://polyhaven.com/a/brass_candleholders |
| Brass Goblets | Poly Haven | CC0 | https://polyhaven.com/a/brass_goblets |
| Brown Mud 03 | Poly Haven | CC0 | https://polyhaven.com/a/brown_mud_03 |
| Brown Mud Leaves 01 | Poly Haven | CC0 | https://polyhaven.com/a/brown_mud_leaves_01 |
| Carved Wooden Plate | Poly Haven | CC0 | https://polyhaven.com/a/carved_wooden_plate |
| Cauldron | Virtual Museums of Małopolska (https://sketchfab.com/WirtualneMuzeaMalopolski) | CC0-1.0 (http://creativecommons.org/publicdomain/zero/1.0/) | https://sketchfab.com/3d-models/cauldron-a66727c1d9a04015968dfec724440b6d |
| cheese | Christian Roder (https://sketchfab.com/croder87) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/cheese-369162946a4943cba3b9fcbffde98020 |
| Cheese Wedge | Meerschaum Digital (https://sketchfab.com/meerschaumdigital) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/cheese-wedge-90952b6638624b9188b18ad286a3a5de |
| Coast Sand Rocks 02 | Poly Haven | CC0 | https://polyhaven.com/a/coast_sand_rocks_02 |
| Dandelion 01 | Poly Haven | CC0 | https://polyhaven.com/a/dandelion_01 |
| Dark Knight | Nick Scott (https://sketchfab.com/Nickjjscott) | CC-BY-NC-4.0 (http://creativecommons.org/licenses/by-nc/4.0/) | https://sketchfab.com/3d-models/dark-knight-e2208bdc46304f6faa18728778986f35 |
| Dry Branches Medium 01 | Poly Haven | CC0 | https://polyhaven.com/a/dry_branches_medium_01 |
| Dry Firewood | DigitalSouls (https://sketchfab.com/DigitalSouls) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/dry-firewood-01edee22484048ff94c64e404e20771b |
| Dry River Pebbles | Poly Haven | CC0 | https://polyhaven.com/a/dry_river_pebbles |
| Folding Wooden Stool | Poly Haven | CC0 | https://polyhaven.com/a/folding_wooden_stool |
| Forrest Ground 01 | Poly Haven | CC0 | https://polyhaven.com/a/forrest_ground_01 |
| Hanging wall chains | Karyu (https://sketchfab.com/karyu.lucca) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/hanging-wall-chains-97bc5d1699c94b619d0666f6eab79ea0 |
| Hay bales | Zbrojmistrz (https://sketchfab.com/zbrojmistrz) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/hay-bales-d6e087f9a2a9416c94918f0503943c17 |
| Kite Shield | Poly Haven | CC0 | https://polyhaven.com/a/kite_shield |
| Leafy Grass | Poly Haven | CC0 | https://polyhaven.com/a/leafy_grass |
| Lily Pads | kirbinator505_ (https://sketchfab.com/kirbinator505_) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/lily-pads-a732c7e7de0d43b8bf498b53fc163831 |
| Long bow, quiver and target | Gnossiennes (https://sketchfab.com/Gnossiennes) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/long-bow-quiver-and-target-de07921a88cb445b8459645b031cc29d |
| Marble Cliff 03 | Poly Haven | CC0 | https://polyhaven.com/a/marble_cliff_03 |
| Medieval Blacksmith Bellows | TomasKiniulis (https://sketchfab.com/TomasKiniulis) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/medieval-blacksmith-bellows-b9eaf7057b194e36b73da1f49cf49886 |
| Medieval Cart | Asylum Nox (https://sketchfab.com/peter.pottiez) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/medieval-cart-5dedd347d77943729475486f0d1d05e8 |
| Medieval Chest | Nillusion (https://sketchfab.com/Nillusion) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/medieval-chest-e84b6208cbb148ab9a32d6c52897dad1 |
| Medieval Market Asset Pack | vmatthew (https://sketchfab.com/vmatthew) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/medieval-market-asset-pack-006ffc4ac5f34a1782f567b07e6605f2 |
| Medieval table and bench | ASHISH (https://sketchfab.com/3dmodelsmith) | CC-BY-SA-4.0 (http://creativecommons.org/licenses/by-sa/4.0/) | https://sketchfab.com/3d-models/medieval-table-and-bench-b188727bc9b34fe4b1a799ca340f5ee9 |
| Mossy Rock | Poly Haven | CC0 | https://polyhaven.com/a/mossy_rock |
| Ornate Medieval Dagger | Poly Haven | CC0 | https://polyhaven.com/a/ornate_medieval_dagger |
| Ornate Medieval Mace | Poly Haven | CC0 | https://polyhaven.com/a/ornate_medieval_mace |
| Ornate War Hammer | Poly Haven | CC0 | https://polyhaven.com/a/ornate_war_hammer |
| Paladin | DJMaesen (https://sketchfab.com/bumstrum) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/paladin-4f1c320f2cec49dc9bf38c6aad2d8ea9 |
| Patterned Cobblestone 02 | Poly Haven | CC0 | https://polyhaven.com/a/patterned_cobblestone_02 |
| Pine Tree | evolveduk (https://sketchfab.com/evolveduk) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/pine-tree-d45218a3fab349e5b1de040f29e7b6f9 |
| Realistic Blacksmith Anvil | olahamieholahamieholahamieh (https://sketchfab.com/olahamieholahamieholahamieh) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/realistic-blacksmith-anvil-9cc130d3ac6f43809d119ceb6b1227c0 |
| Rough Linen | Poly Haven | CC0 | https://polyhaven.com/a/rough_linen |
| Rusty Metal 02 | Poly Haven | CC0 | https://polyhaven.com/a/rusty_metal_02 |
| Rusty Stylized Lute, Free 3D Model \| AI Textured | le7marshall (https://sketchfab.com/le7marshall) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/rusty-stylized-lute-free-3d-model-ai-textured-853d81bc0757435784350ea1b24b1521 |
| Spinning Wheel 01 | Poly Haven | CC0 | https://polyhaven.com/a/spinning_wheel_01 |
| Stone Fire Pit | Poly Haven | CC0 | https://polyhaven.com/a/stone_fire_pit |
| Sweet Potato | Poly Haven | CC0 | https://polyhaven.com/a/sweet_potato |
| Viking Character - Fully Rigged - Game Ready | alihsm (https://sketchfab.com/alihsm) | CC-BY-NC-4.0 (http://creativecommons.org/licenses/by-nc/4.0/) | https://sketchfab.com/3d-models/viking-character-fully-rigged-game-ready-df7d95c63c1a4e12811189d13c215a4b |
| Viking Lantern | RafaelB (https://sketchfab.com/RafaelB) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/viking-lantern-66bc526659434ad891b61167feb4d5a4 |
| Water Lily Flower on Green Lily Pad | emaanrazarizvi (https://sketchfab.com/emaanrazarizvi) | CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) | https://sketchfab.com/3d-models/water-lily-flower-on-green-lily-pad-88d29ec7bbd34e6f9e9288ab5b4e514f |
| Wicker Basket 01 | Poly Haven | CC0 | https://polyhaven.com/a/wicker_basket_01 |
| Wicker Basket 02 | Poly Haven | CC0 | https://polyhaven.com/a/wicker_basket_02 |
| Wine Barrel 01 | Poly Haven | CC0 | https://polyhaven.com/a/wine_barrel_01 |
| Wooden Barrels 01 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_barrels_01 |
| Wooden Bowl 01 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_bowl_01 |
| Wooden Bowl 02 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_bowl_02 |
| Wooden Bucket 01 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_bucket_01 |
| Wooden Bucket 02 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_bucket_02 |
| Wooden Crate 01 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_crate_01 |
| Wooden Crate 02 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_crate_02 |
| Wooden Cutting Board | Poly Haven | CC0 | https://polyhaven.com/a/wooden_cutting_board |
| Wooden Lantern 01 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_lantern_01 |
| Wooden Spoon | Poly Haven | CC0 | https://polyhaven.com/a/wooden_spoon |
| Wooden Stool 01 | Poly Haven | CC0 | https://polyhaven.com/a/wooden_stool_01 |
| Yellow Onion | Poly Haven | CC0 | https://polyhaven.com/a/yellow_onion |
| Pizzo Pernice Puresky (`skybox/day.hdr`, 2K), Industrial Sunset Puresky (`skybox/sunset.hdr`, 2K) | Poly Haven | CC0 | https://polyhaven.com/hdris |
| Kloppenheim 02 Pure Sky (`skybox/night.hdr`, 4K) | Poly Haven | CC0 | https://polyhaven.com/a/kloppenheim_02_puresky |
| Qwantani Night Pure Sky (`skybox/night2.hdr`, 4K) | Poly Haven | CC0 | https://polyhaven.com/a/qwantani_night_puresky |
| Particle Pack | Kenney | CC0 | https://kenney.nl/assets/particle-pack |

### Used in the renders, not in this repository

Their license (Sketchfab Standard) does not allow redistributing them. Download them from the source; once converted they go in `assets/models/local/`, with their scene entries in `assets/scene.local.json` (both git-ignored). The game runs without them.

| Asset | Author | License | Source |
|---|---|---|---|
| Female Armor Model | Alixyz (https://sketchfab.com/ali_kh23) | SKETCHFAB Standard (https://sketchfab.com/licenses) | https://sketchfab.com/3d-models/female-armor-model-8bb9b4b888c34ab9966ba099d6745192 |
| Free Medieval Assassin Girl | Dimentrius3dArtist | Fab Standard License (no redistribution of the raw asset) | https://www.fab.com/listings/2986b290-90ed-4a0e-a891-cacf442033f9 |
| Medieval Woman | Trident.AI (https://sketchfab.com/Trident.AI) | SKETCHFAB Standard (https://sketchfab.com/licenses) | https://sketchfab.com/3d-models/medieval-woman-401245e6825547c89adc71ae41ad8a39 |
| Nordic helmet | Mysanthrope (https://sketchfab.com/Mysanthrope) | SKETCHFAB Standard (https://sketchfab.com/licenses) | https://sketchfab.com/3d-models/nordic-helmet-3bbd3c5727f44280930829e3debf6303 |
| Medieval Civilian 3 | Leonardo Carvalho (https://sketchfab.com/livrosparacriancas) | SKETCHFAB Standard (https://sketchfab.com/licenses) | https://sketchfab.com/3d-models/medieval-civilian-3-d99ca22f06134e8dab28fdfa75d87f31 |
| Historic Miscellaneous Drum Mixed Old 05 | Quixel Megascans | Fab Standard License | https://www.fab.com (Megascans) |
| Ground Cover Foliage Showcase | (see the Fab listing) | Fab Standard License | https://www.fab.com |