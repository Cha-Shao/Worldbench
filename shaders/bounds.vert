#version 440
layout(location=0) in vec3 position;
layout(location=4) in vec3 instanceOffset;
layout(location=2) in vec4 color;
layout(location=0) out vec4 lineColor;
layout(std140,binding=0) uniform Scene { mat4 mvp; } u;
void main() {
    lineColor = color;
    gl_Position = u.mvp * vec4(position+instanceOffset, 1.0);
    // Stable contact at model faces without pulling rear edges through walls.
    gl_Position.z -= 0.0000004 * gl_Position.w;
}
