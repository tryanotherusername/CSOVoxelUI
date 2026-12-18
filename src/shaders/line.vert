#version 460

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec4 inColor;

layout(location = 0) out vec4 outColor;

layout(push_constant) uniform CameraPC {
    mat4 viewProj;
} cam;

void main() {
    outColor = inColor;
    gl_Position = cam.viewProj * vec4(inPos, 1.0);
}
