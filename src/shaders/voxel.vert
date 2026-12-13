#version 460

layout(location = 0) in uint inData0;
layout(location = 1) in uint inData1;

layout(location = 0) out vec2 outUV;
layout(location = 1) out flat uint outTexID;
layout(location = 2) out float outLight;

struct ChunkGPUData {
    vec4 aabbMin;
    vec4 aabbMax;
};

layout(std430, set = 0, binding = 0) readonly buffer ChunkBuffer {
    ChunkGPUData chunks[];
};

layout(push_constant) uniform CameraPC {
    mat4 viewProj;
} cam;

const float FACE_SHADE[6] = float[](0.80, 0.75, 0.85, 0.70, 1.00, 0.50);
const float AO_CURVE[4]   = float[](0.45, 0.65, 0.85, 1.00);

void main() {
    vec3 localPos = vec3(
        float(inData0 & 0x3Fu),
        float((inData0 >> 6u) & 0x3Fu),
        float((inData0 >> 12u) & 0x3Fu)
    );
    uint normalIdx = (inData0 >> 18u) & 0x7u;
    uint ao        = (inData0 >> 21u) & 0x3u;

    outTexID = inData1 & 0xFFFFu;
    outUV    = vec2(float((inData1 >> 16u) & 0xFFu), float((inData1 >> 24u) & 0xFFu));
    outLight = FACE_SHADE[normalIdx] * AO_CURVE[ao];

    vec3 worldPos = chunks[gl_InstanceIndex].aabbMin.xyz + localPos * 40.0;
    gl_Position = cam.viewProj * vec4(worldPos, 1.0);
}
