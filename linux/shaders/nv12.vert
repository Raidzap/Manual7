#version 440

layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_texCoord;

layout(location = 0) out vec2 v_texCoord;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float peaking; // limiar do Sobel, 0 a 1; negativo desliga
    vec2 texel;
};

void main()
{
    v_texCoord = a_texCoord;
    gl_Position = qt_Matrix * vec4(a_pos, 0.0, 1.0);
}
