#version 460

layout(location = 0) in vec2 inUV;
layout(location = 1) in flat uint inTexID;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2DArray texArray;

void main() {
    vec4 texColor = texture(texArray, vec3(inUV, float(inTexID)));
    if (texColor.a < 0.05) discard;
    outColor = texColor;
}
