#ifndef CGPROJECT_SUNLIGHT_HPP
#define CGPROJECT_SUNLIGHT_HPP

#include "modules/Starter.hpp"

/**
 * Represents the unique directional light in the scene, simulating sunlight.
 * Stores light color, direction, and rotation matrix for shadow mapping.
 * The direction is computed by applying the rotation matrix to the +z axis.
 * The color is modulated by intensity.
 */
class SunLight {
public:
    /**
     * Constructs a SunLight instance with specified color, rotation angles, and intensity.
     * The rotation angles are applied to +z axis in right order (z, x, y) to compute the light direction.
     * @param color Light color (RGB) modulated by intensity.
     * @param rotX Rotation around the X-axis in degrees.
     * @param rotY Rotation around the Y-axis in degrees.
     * @param rotZ Rotation around the Z-axis in degrees (default is 0).
     * @param intensity Light intensity multiplier (default is 1.0).
     */
    SunLight(const glm::vec3& color, float rotX, float rotY, float rotZ = 0.0f, float intensity = 1.0f)
            : color{glm::vec4(color*intensity, 1.0f)} {

        rotMat = glm::rotate(glm::mat4(1), glm::radians(rotY), glm::vec3(0.0f,1.0f,0.0f)) *
                 glm::rotate(glm::mat4(1), glm::radians(rotX), glm::vec3(1.0f,0.0f,0.0f)) *
                 glm::rotate(glm::mat4(1), glm::radians(rotZ), glm::vec3(0.0f,0.0f,1.0f));

        direction = glm::vec3(rotMat * glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));
    }

    const glm::vec3& getDirection() const { return direction; }
    const glm::mat4& getRotationMatrix() const { return rotMat; }
    const glm::vec4& getColor() const { return color; }

private:
    /**
     * Light color, modulated by intensity --> may exceed 1.0 bounds
     */
    glm::vec4 color;
    /**
     * Matrix defining the light rotation to apply to +z axis to get the light direction.
     * It is used
     *  - applied to +z axis to compute light direction
     *  - applied in its inverse form to compute the light projection matrix for shadow map
     * It is chosen from a vector of directions, of the same size of lightColors
     */
    glm::mat4 rotMat;
    /**
     * Directional of the unique directional light in the scene --> Represents the sun light
     * It points towards the light source
     */
    glm::vec3 direction;
};


/**
 * Stores a collection of SunLight objects and computes the view-projection matrix used to render the
 * scene from the current light's point of view (shadow map).
 * Handles switching between different lights and provides access to the current light's properties.
 *
 * The shadow box FOLLOWS THE CAMERA (see update()): every point closer than SHADOW_DISTANCE to the focus
 * point (the camera) is inside the shadow map, whatever the sun direction. Farther away the shadows fade
 * out (shadowFactor() in lighting.glsl), so the end of the shadow map is never visible as a hard edge.
 *
 * The box does not move at every frame: it is a bit larger than needed (SHADOW_MARGIN on each side) and is
 * re-centered only when the camera gets closer than that to its border. This keeps the ShadowRenderer's
 * cache of the static shadows valid most of the time: it is re-rendered only when the box moves
 * (getShadowVersion() changes), i.e. once every SHADOW_MARGIN units of walking.
 */
class SunLightManager {
public:
    /** Radius around the camera where the shadows are guaranteed (the camera's far plane is much farther:
     *  covering it all with one map would make the texels huge) */
    static constexpr float SHADOW_DISTANCE = 120.0f;
    /** Slack between the needed sphere and the box: how far the camera moves before the box is re-centered */
    static constexpr float SHADOW_MARGIN = 20.0f;
    /** Extra depth of the box towards the sun, for the casters outside the sphere whose shadows fall inside
     *  it (long shadows at sunset). NOTE: SHADOW_BIAS in lighting.glsl is relative to the box depth
     *  (2 * (DISTANCE + MARGIN) + REACH = 380 units, about as the old fixed box) */
    static constexpr float SHADOW_CASTER_REACH = 100.0f;

    SunLightManager() : index(0) {}

    /**
     * Places the shadow box around the focus point (call every frame, before using getLightVP()).
     * @param focus    world point the shadows are centered on (the camera)
     * @param mapSize  resolution of the shadow map: the box is moved by whole texels, so that the shadows
     *                 of the static objects do not shift by fractions of a texel when it is re-centered
     */
    void update(const glm::vec3 &focus, uint32_t mapSize) {
        /* Light view: the inverse of the light rotation (the world as seen from the sun, which looks
         * towards -z of its frame). Rotations preserve distances, so a sphere of radius R around the focus
         * is, in light space, inside the cube of half side R around the focus' light-space position */
        const glm::mat4 lightView = glm::inverse(lights[index].getRotationMatrix());
        const glm::vec3 c = glm::vec3(lightView * glm::vec4(focus, 1.0f));

        const float half = SHADOW_DISTANCE + SHADOW_MARGIN;
        const glm::vec3 d = glm::abs(c - boxCenter);
        if(boxIndex == (int)index && d.x <= SHADOW_MARGIN && d.y <= SHADOW_MARGIN && d.z <= SHADOW_MARGIN)
            return;		// the sphere is still inside the box: keep it (and the cached static shadows)

        // Re-center the box, snapped to the texel grid
        const float texel = 2.0f * half / (float)mapSize;
        boxCenter = glm::vec3(glm::round(glm::vec2(c) / texel) * texel, c.z);
        boxIndex = index;
        version++;

        /* Orthographic projection of the box. Vulkan's clip space: x, y in [-1,1] with y pointing DOWN, z in [0,1]
         *   - orthoRH_ZO already gives z in [0,1]; its near/far are distances along -z, hence the minus signs:
         *     the box goes from SHADOW_DISTANCE + MARGIN below the focus (away from the sun) to
         *     SHADOW_DISTANCE + MARGIN + CASTER_REACH above it (towards the sun)
         *   - y is flipped by negating the whole y row ([1][1] and the translation [3][1]): without it the
         *     shadow map would be mirrored, and the reversed triangle winding would make back-face culling
         *     drop the faces facing the sun. NOTE: negating only [1][1] (as for the camera matrices) works only
         *     for a box centered on the light's axis; off-center, it mirrors the box to the opposite side */
        const float zNear = -(boxCenter.z + half + SHADOW_CASTER_REACH);
        const float zFar  = -(boxCenter.z - half);
        glm::mat4 lightProj = glm::orthoRH_ZO(boxCenter.x - half, boxCenter.x + half,
                                              boxCenter.y - half, boxCenter.y + half, zNear, zFar);
        lightProj[1][1] *= -1;
        lightProj[3][1] *= -1;
        lightVP = lightProj * lightView;
    }

    /**
     * Changes the current light to the next one in the vector, in circular fashion.
     * (The torches react to the change of isNight(), see LightSystem::setNight)
     */
    void nextLight() {
        index = (index + 1) % lights.size();
    }
    /** Selects the i-th light (0 day, 1 sunset, 2 night with moonlight, 3 dark night) */
    void setLight(int i) {
        if(i >= 0 && i < (int)lights.size()) index = i;
    }
    /** Display name of the i-th light (same order as the lights vector) */
    static const char *lightName(int i) {
        static const char *names[] = {"Day", "Sunset", "Night (moonlight)", "Dark night"};
        return i >= 0 && i < 4 ? names[i] : "?";
    }

    /** True when the current sun gives (almost) no light: the night, when the torches are needed */
    bool isNight() const {
        return glm::length(glm::vec3(getColor())) < 0.1f;
    }

    const glm::vec3& getDirection() const { return lights[index].getDirection(); }
    const glm::vec4& getColor() const {
        return lights[index].getColor(); }
    const glm::mat4& getLightVP() const { return lightVP; }

    /** The HDR sky map of a light (scene.json, SkyBox material, slots hdr0..3): its radiance scale (each map has
     *  its own exposure) and its rotation around the vertical axis, in degrees */
    struct Sky {
        float scale;
        float yawDeg;
    };
    const Sky &getSky() const { return skies[index]; }
    const int getIndex() const { return index; }
    const int getNumLights() const { return lights.size(); }
    /** Changes whenever getLightVP() changes (other light, or box re-centered): the static shadows must be redrawn */
    uint32_t getShadowVersion() const { return version; }

private:
    /**
     * Index of the current light color in scene wrt the array lightColors
     * NOTE: Also rendered skybox should be changed accordingly, and for this
     *   lightColors.size() textures for skybox instance are expected in the json file
     */
    size_t index;
    /**
     * Vector of SunLight objects representing the different light conditions in the scene.
     */
    const std::vector<SunLight> lights{
        SunLight(glm::vec3(1.0f, 1.0f, 1.0f), -80.0f, 10.0f, 0.0f, 3.0f), // full day
        SunLight(glm::vec3(1.0f, 0.2f, 0.2f), -30.0f, -31.0f, 0.0f, 1.5f), // sunset
        SunLight(glm::vec3(0.3f, 0.3f, 0.6f), -5.0f, -60.0f), // night with light
        SunLight(glm::vec3(0.0f, 0.0f, 0.0f), -1.0f, -90.0f) // night full dark
    };
    /** HDR skies, in the order of the lights. Scales chosen so that each map's median brightness matches the old
     *  8-bit sky of the same light (to be replaced by a calibration against the sun) */
    const std::vector<Sky> skies{
        {1.8f, 0.0f},       // day
        {0.4f, 0.0f},       // sunset
        {0.085f, 0.0f},     // night with moonlight
        {0.05f, 0.0f}       // night full dark
    };
    /** Current shadow box: center in light space, and the light it was computed for (-1: none yet) */
    glm::vec3 boxCenter{0.0f};
    int boxIndex = -1;
    uint32_t version = 0;
    /**
     * Light View Projection matrix of the current light and box
     * Actual projection matrix used to render the scene from light pov, in shadow mapping render pass
     */
    glm::mat4 lightVP{1.0f};
};


#endif //CGPROJECT_SUNLIGHT_HPP
