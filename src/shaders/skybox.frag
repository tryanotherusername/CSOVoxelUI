#version 460

layout(location = 0) in vec2 inUV;
layout(location = 1) in flat uint inFace;
layout(location = 2) in vec3 inDir;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2DArray texArray;

layout(push_constant) uniform SkyboxPC {
    mat4 viewProjNoTrans;
    uvec4 tex0; // rt, lf, bk, ft
    uvec4 tex1; // up, dn, hasSkybox, 0
} pc;

void main() {
    uint tid = 0u;
    if (inFace == 0u) tid = pc.tex0.x;
    else if (inFace == 1u) tid = pc.tex0.y;
    else if (inFace == 2u) tid = pc.tex0.z;
    else if (inFace == 3u) tid = pc.tex0.w;
    else if (inFace == 4u) tid = pc.tex1.x;
    else tid = pc.tex1.y;

    if (pc.tex1.z != 0u && tid != 0u) {
        vec2 uv = clamp(inUV, vec2(0.004), vec2(0.996));
        outColor = vec4(texture(texArray, vec3(uv, float(tid))).rgb, 1.0);
    } else {
        float t = clamp(normalize(inDir).z * 0.5 + 0.5, 0.0, 1.0);
        vec3 horizon = vec3(0.55, 0.72, 0.88);
        vec3 zenith  = vec3(0.20, 0.40, 0.72);
        vec3 ground  = vec3(0.22, 0.25, 0.30);
        vec3 col = (t >= 0.5) ? mix(horizon, zenith, (t - 0.5) * 2.0) : mix(ground, horizon, t * 2.0);
        outColor = vec4(col, 1.0);
    }
}
