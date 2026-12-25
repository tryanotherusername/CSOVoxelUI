#version 460

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in uint inTexID;

layout(location = 0) out vec2 outUV;
layout(location = 1) out flat uint outTexID;
layout(location = 2) out float outLight;
layout(location = 3) out float outAlpha;

struct MdlInstanceGPU {
    vec4 posAndYaw;
    vec4 scaleAlphaMesh;
};

layout(std430, set = 0, binding = 0) readonly buffer InstanceBuffer {
    MdlInstanceGPU instances[];
};

layout(push_constant) uniform CameraPC {
    mat4 viewProj;
} cam;

void main() {
    MdlInstanceGPU inst = instances[gl_InstanceIndex];
    float yaw = inst.posAndYaw.w;
    float c = cos(yaw);
    float s = sin(yaw);
    float scale = inst.scaleAlphaMesh.x;

    vec3 p = inPos * scale;
    vec3 rotPos = vec3(p.x * c - p.y * s, p.x * s + p.y * c, p.z) + inst.posAndYaw.xyz;
    vec3 rotNorm = normalize(vec3(inNormal.x * c - inNormal.y * s, inNormal.x * s + inNormal.y * c, inNormal.z));

    vec3 sunDir = normalize(vec3(0.4, 0.5, 0.8));
    float lit = clamp(dot(rotNorm, sunDir) * 0.55 + 0.45, 0.25, 1.0);
    outLight = (inst.scaleAlphaMesh.w > 0.5) ? 1.0 : lit;
    outUV = inUV;
    outTexID = inTexID;
    outAlpha = inst.scaleAlphaMesh.y;

    gl_Position = cam.viewProj * vec4(rotPos, 1.0);
}
