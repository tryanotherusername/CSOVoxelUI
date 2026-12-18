#version 460

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in uint inTexID;
layout(location = 4) in float inAlpha;
layout(location = 5) in uint inFlags;

layout(location = 0) out vec2 outUV;
layout(location = 1) out flat uint outTexID;
layout(location = 2) out float outLight;
layout(location = 3) out float outAlpha;

layout(push_constant) uniform CameraPC {
    mat4 viewProj;
} cam;

void main() {
    vec3 sunDir = normalize(vec3(0.4, 0.5, 0.8));
    float ndl = dot(normalize(inNormal), sunDir);
    outLight = ((inFlags & 1u) != 0u) ? 1.0 : clamp(ndl * 0.45 + 0.60, 0.40, 1.0);
    outUV = inUV;
    outTexID = inTexID;
    outAlpha = inAlpha;
    gl_Position = cam.viewProj * vec4(inPos, 1.0);
}
