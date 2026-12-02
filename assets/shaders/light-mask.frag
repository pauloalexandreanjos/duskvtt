#version 450
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;
layout(set = 2, binding = 0) uniform sampler2D illumination;
void main() {
    float brightness = clamp(texture(illumination, uv).r, 0.0, 1.0);
    outColor = vec4(0, 0, 0, 1.0 - brightness);
}
