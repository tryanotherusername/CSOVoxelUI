#version 460

layout(location = 0) out vec2 outUV;
layout(location = 1) out flat uint outFace;
layout(location = 2) out vec3 outDir;

layout(push_constant) uniform SkyboxPC {
    mat4 viewProjNoTrans;
    uvec4 tex0; // rt, lf, bk, ft
    uvec4 tex1; // up, dn, hasSkybox, 0
} pc;

// 6 faces * 6 verts = 36 verts (inside-facing cube: rt=+X, lf=-X, bk=-Y, ft=+Y, up=+Z, dn=-Z)
const vec3 POS[36] = vec3[](
    // 0: rt (+X)
    vec3( 1,  1, -1), vec3( 1, -1, -1), vec3( 1, -1,  1), vec3( 1,  1, -1), vec3( 1, -1,  1), vec3( 1,  1,  1),
    // 1: lf (-X)
    vec3(-1, -1, -1), vec3(-1,  1, -1), vec3(-1,  1,  1), vec3(-1, -1, -1), vec3(-1,  1,  1), vec3(-1, -1,  1),
    // 2: bk (-Y)
    vec3( 1, -1, -1), vec3(-1, -1, -1), vec3(-1, -1,  1), vec3( 1, -1, -1), vec3(-1, -1,  1), vec3( 1, -1,  1),
    // 3: ft (+Y)
    vec3(-1,  1, -1), vec3( 1,  1, -1), vec3( 1,  1,  1), vec3(-1,  1, -1), vec3( 1,  1,  1), vec3(-1,  1,  1),
    // 4: up (+Z)
    vec3(-1, -1,  1), vec3( 1, -1,  1), vec3( 1,  1,  1), vec3(-1, -1,  1), vec3( 1,  1,  1), vec3(-1,  1,  1),
    // 5: dn (-Z)
    vec3(-1,  1, -1), vec3( 1,  1, -1), vec3( 1, -1, -1), vec3(-1,  1, -1), vec3( 1, -1, -1), vec3(-1, -1, -1)
);

const vec2 UVS[6] = vec2[](
    vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0),
    vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(0.0, 0.0)
);

void main() {
    uint vid = gl_VertexIndex % 36u;
    vec3 p = POS[vid];
    outFace = vid / 6u;
    outUV = UVS[vid % 6u];
    outDir = p;
    vec4 clip = pc.viewProjNoTrans * vec4(p, 1.0);
    gl_Position = clip.xyww;
}
