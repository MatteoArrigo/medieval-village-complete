# Characters, animation and physics

The player, the villagers, and how they move through the scene: skeletal animation, a kinematic character controller on Bullet, foot inverse kinematics, and the pipeline that brought new characters into the engine.

![Villagers at the night feast](media/character-villagers.jpg)

## Skeletal animation

- **GPU skinning** with 4 joint weights per vertex, in the scene pass and in the shadow pass (characters cast correct shadows).
- **Clips from glTF**, sampled per joint (translation, rotation, scale), composed down the hierarchy and multiplied by the inverse bind matrices.
- **Cross-fades** between states (idle, walk, run, jump, talk): the two clips' T/R/S are interpolated *before* building the matrices, so rotations stay valid (quaternion slerp, not a blend of matrices).
- **The player and six characters with dialogues** (guards and knights), plus animated villagers at the feast and animated props (a chest, the forge's bellows), driven by the `character` and `animation` components in `scene.json`.
- **NPC interactions**: walk up to a villager and press E for a dialogue with state changes; walk away and it ends. Objects (torches, lanterns, crane wheels) are toggled through the `interactable` component, which flips a flag that the light and rotator systems read.

## Character controller

The first version of the player was a dynamic Bullet rigid body pushed by velocities. It floated about 0.8 m above the floor, got stuck on the edges of the walkways, and walked at a quarter of its speed up slopes. It was replaced with a **kinematic controller**: every frame it computes where the capsule wants to go and asks Bullet where it can actually go, with convex sweeps.

- **Collide and slide**: sweep, stop at the contact, project the rest of the move on the hit plane, sweep again (up to 4 times, for corners). Slopes steeper than 45° act as walls.
- **Step up and ground snapping**: small edges (plank borders, walkway edges) are climbed; going down a slope or a step, the capsule snaps to the floor below instead of flying off it.
- **Step smoothing**: the visual model follows the capsule with a short delay on vertical jumps, which halves the largest one-frame "pop" of the model on plank edges.
- **Triangle-mesh colliders** for the buildings and the walkways, with Bullet's internal-edge information so the capsule does not bump on the seams between triangles.

| Measurement (scripted routes) | Rigid body | Kinematic controller |
|---|---|---|
| Feet above the floor while walking | +0.69 … +0.85 m | mean 0.00 m, mean \|gap\| 0.9–1.3 cm (with foot IK) |
| Crossing the boardwalk (13.9 m) | blocked at its edge | 5.8 s at walking speed |
| Walk 4 s up the 20° shore | 2.55 m | 9.01 m (full speed) |
| Largest float running downhill | 7.0 cm | none |
| Jump onto the walkway edge | hangs 2 s on the edge | lands |

## Foot IK

The animations assume a flat floor; on slopes and planks one foot ends up inside the floor or above it. After the animation is sampled, the IK corrects the player's legs:

1. A **ray down** under each foot finds its floor; the correction is the floor's height relative to the model's origin, smoothed over time.
2. The **pelvis** is lowered by the larger downward correction, so the lower foot can reach its floor.
3. Each leg is solved as a **two-bone chain** (thigh–shin–foot): the knee bends to match the hip–target distance (law of cosines), then the whole leg rotates about the hip to point the ankle at the target.
4. The IK's weight fades in on the ground and out in the air, so jumps and landings stay natural.

Measured as the mean gap between the planted foot and its floor: walking the slope **2.8 → 1.0 cm**, the 20° shore **3.1 → 1.1 cm** (deepest penetration 7.4 → 1.5 cm), the walkway **1.7 → 0.9 cm**. The physics is unaffected: the distances covered are identical with and without IK.

## Bringing new characters in

The newer characters (the paladin, the vikings, the dark knights, the two women) were downloaded from Sketchfab and Fab with incompatible rigs. A Blender and Python pipeline turns them into characters the engine can play:

- **Rig**: the original rig removed (rest pose kept), one mesh in metres, auto-rigged with Mixamo, then skin weights fixed where the auto-rigger failed (a robe that tore between the legs now follows the hips).
- **Retargeting**: the animation clips of the village's original characters are copied onto the new skeletons by bone name, so every character shares the same set of states.
- **Materials** rebuilt as physically valid PBR textures; hair, beards and cut-out cloth drawn two-sided.

## Testing it

- **Scripted walks** (`CG_AUTOWALK`): the player follows a script (`walk`, `run`, `turn`, `jump`, `wait`) with a fixed time step, and logs per-segment statistics: time airborne, floor gap, foot-to-floor gap, steps, snaps, visual pops. Every change to the controller and the IK was measured on the same routes before and after.
- **Side camera** (`CG_SIDECAM`): a low camera beside the player, looking at the feet, for screenshots of the contact with the floor.
- **Debug panel**: fly mode, foot IK and step smoothing toggles, any animation clip of the player on demand.

See [usage.md](usage.md) for the options.
