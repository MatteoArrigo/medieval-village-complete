/*
 * Linear blend skinning, shared by the vertex shaders of the skinned meshes (surface/skinned.vert and
 * shadow/skinned.vert). Includes common.glsl.
 *
 * Every vertex follows up to 4 joints (VDchar: JOINTS_0 / WEIGHTS_0). The Joints buffer holds, for each
 * joint, world matrix * current global transform * inverse bind matrix (see CharacterSystem), so the
 * world placement of the character is already included and the object's own model matrix is not used.
 * The matrices are blended once and then applied: transforms are linear, so (sum w_i M_i) p is equal to
 * sum w_i (M_i p), the weighted average of the positions given by each joint.
 */

#ifndef SKINNING_GLSL
#define SKINNING_GLSL

#include "common.glsl"

struct SkinMatrices {
    mat4 model;     // blended world matrix of the vertex
    mat4 normal;    // blended inverse transpose, for the normals
};

/* Influences of joints out of range (a mesh that does not match its skeleton, or a skeleton with more
 * than MAX_JOINTS joints) are ignored and the other weights renormalized, instead of reading the joints
 * of another object. */
SkinMatrices skinMatrices(ObjectData obj, uvec4 jointIndex, vec4 jointWeight) {
    int base = obj.i0.x;                // first joint of this object in the Joints buffer
    uint count = uint(obj.i0.y);        // number of joints of this object
    SkinMatrices s = SkinMatrices(mat4(0.0), mat4(0.0));
    float weightSum = 0.0;
    for (int k = 0; k < 4; k++) {
        if (jointIndex[k] < count && jointWeight[k] > 0.0) {
            JointData J = joints[base + int(jointIndex[k])];
            s.model += jointWeight[k] * J.model;
            s.normal += jointWeight[k] * J.normal;
            weightSum += jointWeight[k];
        }
    }
    if (weightSum > 0.0) {
        s.model /= weightSum;
        s.normal /= weightSum;
    }
    return s;
}

#endif
