#version 440
// The shared texture is already in display space. Never treat its opacity
// as linear depth, even when the Qt fallback uses screen-space lighting.
layout(location=0) out vec4 fragColor;
layout(std140,binding=0) uniform OutputSize { vec4 scale; } u;
layout(binding=1) uniform sampler2D completedScene;
void main() {
    fragColor = vec4(textureLod(completedScene, gl_FragCoord.xy * u.scale.xy, 0.).rgb, 1.);
}
