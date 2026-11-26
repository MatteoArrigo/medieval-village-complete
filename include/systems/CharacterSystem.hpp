#pragma once
#include <vector>
#include <deque>
#include <memory>
#include <glm/glm.hpp>
#include "Character.hpp"
#include "Utils.hpp"
#include "scene/World.hpp"
#include "scene/Components.hpp"
#include "render/Renderer.hpp"
#include "FootIK.hpp"

class PhysicsWorld;

/**
 * Character system: creates a Character (animations, states, dialogues) for every entity with a
 * CharacterComponent, advances their animations and writes the resulting joint matrices into the
 * render objects of their RenderComponent.
 */
class CharacterSystem {
public:
    /**
     * Creates the characters of the world (their animation clips come from the asset files).
     * @return 0 on success
     */
    int init(World &world, const AssetLibrary &assets);

    /**
     * Finds the nearest Character in "Idle" state to the given position within getMaxDistance().
     * @return the character, or nullptr if none found.
     */
    std::shared_ptr<Character> getNearestCharacter(const glm::vec3& playerPos) const;

    /** All the characters, in entity order */
    const std::vector<std::shared_ptr<Character>>& getCharacters() const { return characters; }

    /**
     * Advances the animations of all the characters and writes the resulting joint matrices of their
     * meshes in the Renderer (joints buffer), ready to be used by the skinning vertex shaders.
     * @param deltaT      duration of the last frame
     * @param hidden      entity whose meshes are moved underground, e.g. the player in first-person view
     *                    (NO_ENTITY: none)
     */
    void updateAnimations(float deltaT, World &world, Renderer &renderer, Entity hidden = NO_ENTITY);
    /** Advances the characters' animations as updateAnimations() does, without sampling the skeletons (the next
     *  updateAnimations() does): the capture's fast-forward. The state is the characters' AnimBlenders */
    void advanceAnimations(float deltaT);

    /** Matrix from the space of the skinned character meshes (Mixamo: centimeters, Z up) to their entity's space */
    static const glm::mat4 &adaptMatrix();
    /** World position of a joint (node index from SkeletalAnimation::findJoint) after the last updateAnimations(),
     *  with the entity's transform (also when the meshes are hidden in first-person view) */
    static glm::vec3 jointWorldPosition(Character &character, const World &world, int node);

    /** Foot IK for one character (the player): applied after its skeleton is sampled, with the floor of `physics` */
    void setFootIK(Entity e, FootIK *ik, const PhysicsWorld *physics) { footIKEntity = e; footIK = ik; footIKPhysics = physics; }

    /** Cleans up all the animation data */
    void cleanup();

    /** Maximum distance to consider a Character "near" for interaction */
    float getMaxDistance() const { return maxDistance; }

private:
    static constexpr float ANIMATION_SPEED = 0.85f;		// the clips play a little slower than authored
    std::vector<std::shared_ptr<Character>> characters;
    /** Animation clips of each character (deque: the SkeletalAnimations keep pointers into it) */
    std::deque<std::vector<Animations>> anims;
    constexpr static float maxDistance = 5.0f;
    Entity footIKEntity = NO_ENTITY;
    FootIK *footIK = nullptr;
    const PhysicsWorld *footIKPhysics = nullptr;
};
