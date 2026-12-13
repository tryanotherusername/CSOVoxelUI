#version 460

layout(location = 0) in vec2 inUV;
layout(location = 1) in flat uint inTexID;
layout(location = 2) in float inLight;

layout(location = 0) out vec4 outColor;

layout(set = 1, binding = 0) uniform sampler2DArray texArray;

void main() {
    vec4 texColor = texture(texArray, vec3(inUV, float(inTexID)));
    if (texColor.a < 0.5) discard;
    outColor = vec4(texColor.rgb * inLight, 1.0);
}
