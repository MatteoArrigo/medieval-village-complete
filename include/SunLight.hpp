#ifndef CGPROJECT_SUNLIGHT_HPP
#define CGPROJECT_SUNLIGHT_HPP

#include "modules/Starter.hpp"
#include "render/SkyMeasure.hpp"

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
 * Stores a collection of SunLight objects (the presets: day, sunset, nights).
 * Handles switching between different lights and provides access to the current light's properties.
 * (The shadow map's box around the camera: SunShadowBox.)
 *
 * SKY LIGHTING. Each light has an HDR sky map (SkyBox material, slots hdr0..3). calibrate() measures the maps
 * (measureSky) and derives from them, for each light (see CALIBRATION):
 *  - the scale of the map's radiance (each map has its own exposure) -> the scene's relative units
 *  - the sun's direction: the light keeps its azimuth (the composition of the shots), its elevation becomes the
 *    map's, and the sky is turned around the vertical axis to bring the map's sun there
 *  - the sun's color (the map's disc) and illuminance
 *  - the ambient light: the sky's illuminance on the ground (a constant stand-in for image-based lighting)
 * The hand-set lights (lights) are the presets' definitions: their azimuth always, their elevation and color
 * where the sun does not come from the map. Before calibrate() they are used as they are.
 */
class SunLightManager {
public:
    SunLightManager() : index(0) {}

    /** Derives the sky-lit version of every light from the measurements of their HDR skies (one per light) */
    void calibrate(const std::vector<SkyMeasurement> &skyMaps) {
        skyLights.clear();
        calibratedSkies.clear();
        ambients.clear();
        measurements = skyMaps;
        for(size_t i = 0; i < lights.size(); i++) {
            const Calibration &c = CALIBRATION[i];
            const SkyMeasurement &m = skyMaps[i];
            // The legacy light's direction: azimuth (kept) and elevation
            const glm::vec3 d = lights[i].getDirection();
            const float azimuth = glm::degrees(std::atan2(d.x, d.z));
            float elevation = glm::degrees(std::asin(glm::clamp(d.y, -1.0f, 1.0f)));

            // Scale of the map: from the target sky illuminance, or else from the target sun illuminance
            const float Esky = luminance(m.skyIlluminance), Esun = luminance(m.sunIlluminance);
            const float scale = c.skyIlluminance > 0.0f ? c.skyIlluminance / std::max(Esky, 1e-6f)
                                                        : c.sunIlluminance / std::max(Esun, 1e-6f);
            float yaw = 0.0f;
            glm::vec3 color = glm::vec3(lights[i].getColor());
            if(c.sunFromMap) {
                color = m.sunIlluminance;
                elevation = m.sunElevationDeg;
                yaw = m.sunAzimuthDeg - azimuth;		// the sky turned so that its sun is at the light's azimuth
            }
            // Color normalized to luminance 1, times the target illuminance
            const float Y = luminance(color);
            const glm::vec3 unitColor = Y > 0.0f ? color / Y : glm::vec3(0.0f);
            skyLights.emplace_back(unitColor, -elevation, azimuth, 0.0f, c.sunIlluminance);
            calibratedSkies.push_back({scale, yaw});
            /* Ambient: radiance of a Lambertian surface lit by the whole sky is albedo * E_sky / pi. The materials'
             * ambient factor (aoFactor) is 0.5 for most of them: the shaders multiply ambient factor x this, so
             * the reference 0.5 gives exactly albedo * E_sky / pi */
            ambients.push_back(m.skyIlluminance * scale / (glm::pi<float>() * 0.5f));
        }
    }
    bool isCalibrated() const { return !skyLights.empty(); }
    /** Default exposure of the i-th light, in EV */
    static float defaultExposureEV(int i) { return i >= 0 && i < 4 ? CALIBRATION[i].exposureEV : 0.0f; }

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

    /** True at night, when the torches are needed (the dark night: as with the original lights, where the sun
     *  of that preset gave no light) */
    bool isNight() const { return NIGHT[index]; }

    const glm::vec3& getDirection() const { return current().getDirection(); }
    const glm::vec4& getColor() const { return current().getColor(); }
    /** Ambient light (rgb): multiplies the materials' ambient term (1 before calibrate()) */
    glm::vec3 getAmbient() const { return isCalibrated() ? ambients[index] : glm::vec3(1.0f); }
    /** The measurement of the current light's HDR sky (valid only after calibrate()) */
    const SkyMeasurement &getMeasurement() const { static const SkyMeasurement none; return isCalibrated() ? measurements[index] : none; }
    /** The sun's frame: a rotation whose +z axis points towards the sun (for its shadow map, SunShadowBox) */
    const glm::mat4& getFrame() const { return current().getRotationMatrix(); }

    /** The HDR sky map of a light (scene.json, SkyBox material, slots hdr0..3): its radiance scale (each map has
     *  its own exposure) and its rotation around the vertical axis, in degrees */
    struct Sky {
        float scale;
        float yawDeg;
    };
    const Sky &getSky() const { static const Sky none{1.0f, 0.0f}; return isCalibrated() ? calibratedSkies[index] : none; }
    const int getIndex() const { return index; }
    const int getNumLights() const { return lights.size(); }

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
    /**
     * How each light (same order) is derived from its sky, in relative units (docs/improvements/01.hdr/03,
     * section 3.3: the absolute scale is arbitrary, the exposure of each light adapts to it).
     *  skyIlluminance  target E_sky on the ground: sets the map's scale (if <= 0, the sun's target sets it)
     *  sunIlluminance  the sun light's illuminance (luminance)
     *  sunFromMap      the sun's color and elevation from the map's disc (otherwise the original light's)
     *  - day: the map's sun is the reference: E_sun = 3, as the original day sun, and the sky keeps its measured
     *    ratio to it (about 1:6, close to a real clear day)
     *  - sunset: the map's sun is on the horizon behind haze: measured, its direct light is only 7% of the sky's.
     *    Kept at its measured color and direction, but raised to twice the sky (an artistic choice: the warm
     *    low light and its long shadows are what makes the sunset)
     *  - nights: the moonless map, at a low level; the moonlight keeps the original direction and blue tint
     *  exposureEV      the light's default exposure (the debug panel's starting value)
     */
    struct Calibration {
        float skyIlluminance;
        float sunIlluminance;
        bool sunFromMap;
        float exposureEV;
    };
    static constexpr Calibration CALIBRATION[4] = {
        {-1.0f,  3.0f,  true,  0.0f},      // day
        {0.5f,   1.0f,  true,  2.0f},      // sunset
        {0.06f,  0.15f, false, 2.5f},      // night with moonlight
        {0.04f,  0.0f,  false, 2.0f}       // night full dark
    };
    static constexpr bool NIGHT[4] = {false, false, false, true};

    std::vector<SunLight> skyLights;			// the calibrated lights (empty before calibrate())
    std::vector<Sky> calibratedSkies;
    std::vector<glm::vec3> ambients;
    std::vector<SkyMeasurement> measurements;
    const SunLight &current() const { return isCalibrated() ? skyLights[index] : lights[index]; }
};


#endif //CGPROJECT_SUNLIGHT_HPP
