#pragma once
#include <vector>
#include <deque>
#include <memory>
#include <glm/glm.hpp>
#include "character.hpp"
#include "Utils.hpp"
#include "scene/World.hpp"
#include "scene/Components.hpp"
#include "render/Renderer.hpp"

/**
 * Character system: creates a Character (animations, states, dialogues) for every entity with a
 * CharacterComponent, advances their animations and writes the resulting joint matrices into the
 * render objects of their RenderComponent.
 */
class CharManager {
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

    /** The character of the entity with the PlayerComponent (nullptr if none) */
    std::shared_ptr<Character> getPlayer() const { return player; }

    /**
     * Advances the animations of all the characters and writes the resulting joint matrices of their
     * meshes in the Renderer (joints buffer), ready to be used by the skinning vertex shaders.
     * @param deltaT      duration of the last frame
     * @param hidePlayer  if true, the player's meshes are moved underground (first-person view)
     */
    void updateAnimations(float deltaT, World &world, Renderer &renderer, bool hidePlayer);

    /** Cleans up all the animation data */
    void cleanup();

    /** Maximum distance to consider a Character "near" for interaction */
    float getMaxDistance() const { return maxDistance; }

private:
    std::vector<std::shared_ptr<Character>> characters;
    std::shared_ptr<Character> player;
    /** Animation clips of each character (deque: the SkeletalAnimations keep pointers into it) */
    std::deque<std::vector<Animations>> anims;
    constexpr static float maxDistance = 5.0f;
};
