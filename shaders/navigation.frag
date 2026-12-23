#version 440
layout(location=0) in vec2 qt_TexCoord0;
layout(location=0) out vec4 fragColor;
layout(std140,binding=0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 offset;
} u;
layout(binding=1) uniform sampler2D source;
void main() {
    vec2 uv=qt_TexCoord0;
    fragColor=(.62*texture(source,uv)+.19*(texture(source,uv-u.offset)+texture(source,uv+u.offset)))*u.qt_Opacity;
}
