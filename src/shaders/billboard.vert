#version 460

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec2 inSize;
layout(location = 2) in uvec4 inParams; // texID, gridW, gridH, gridIdx
layout(location = 3) in uvec2 inModes;  // blendMode, bbType

layout(location = 0) out vec2 outUV;
layout(location = 1) out flat uint outTexID;

layout(push_constant) uniform BillboardPC {
    mat4 viewProj;
    vec4 camRight;
    vec4 camUp;
    vec4 camPos;
} pc;

const vec2 CORNERS[6] = vec2[](
    vec2(-0.5, -0.5),
    vec2( 0.5, -0.5),
    vec2( 0.5,  0.5),
    vec2(-0.5, -0.5),
    vec2( 0.5,  0.5),
    vec2(-0.5,  0.5)
);

void main() {
    vec2 c = CORNERS[gl_VertexIndex % 6];
    vec3 right = pc.camRight.xyz;
    vec3 up = pc.camUp.xyz;

    if (inModes.y == 6u) { // XY_PLANE
        right = vec3(1.0, 0.0, 0.0);
        up = vec3(0.0, 1.0, 0.0);
    } else if (inModes.y == 2u) { // VIEWORG_ZFIXED
        vec2 toCam = pc.camPos.xy - inPos.xy;
        float len = length(toCam);
        vec2 dir = (len > 1e-4) ? (toCam / len) : vec2(0.0, 1.0);
        right = vec3(-dir.y, dir.x, 0.0);
        up = vec3(0.0, 0.0, 1.0);
    }

    vec3 worldPos = inPos + right * (c.x * inSize.x) + up * (c.y * inSize.y);

    uint gw = max(1u, inParams.y);
    uint gh = max(1u, inParams.z);
    uint gidx = inParams.w % (gw * gh);
    uint col = gidx % gw;
    uint row = gidx / gw;

    outUV = vec2(
        (float(col) + (c.x + 0.5)) / float(gw),
        (float(row) + (0.5 - c.y)) / float(gh)
    );
    outTexID = inParams.x;
    gl_Position = pc.viewProj * vec4(worldPos, 1.0);
}
