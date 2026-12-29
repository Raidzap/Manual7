#version 440

layout(location = 0) in vec2 v_texCoord;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float peaking; // limiar do Sobel, 0 a 1; negativo desliga
    vec2 texel;
};

layout(binding = 1) uniform sampler2D yTex;
layout(binding = 2) uniform sampler2D uvTex;

void main()
{
    float y = texture(yTex, v_texCoord).r;
    vec2 uv = texture(uvTex, v_texCoord).rg - vec2(0.5, 0.5);
    float yy = 1.16438356 * max(0.0, y - 0.0627451);
    float r = yy + 1.59602678 * uv.y;
    float g = yy - 0.39176229 * uv.x - 0.81296765 * uv.y;
    float b = yy + 2.01723214 * uv.x;
    vec3 rgb = clamp(vec3(r, g, b), 0.0, 1.0);
    // Focus peaking do Manual7 (m7_peaking): Sobel L1 na luminancia, com 6
    // como maximo possivel, em verde sobre a borda. So na previa.
    if (peaking >= 0.0) {
        float a0 = texture(yTex, v_texCoord + texel * vec2(-1, -1)).r;
        float a1 = texture(yTex, v_texCoord + texel * vec2( 0, -1)).r;
        float a2 = texture(yTex, v_texCoord + texel * vec2( 1, -1)).r;
        float b0 = texture(yTex, v_texCoord + texel * vec2(-1,  0)).r;
        float b2 = texture(yTex, v_texCoord + texel * vec2( 1,  0)).r;
        float c0 = texture(yTex, v_texCoord + texel * vec2(-1,  1)).r;
        float c1 = texture(yTex, v_texCoord + texel * vec2( 0,  1)).r;
        float c2 = texture(yTex, v_texCoord + texel * vec2( 1,  1)).r;
        float gx = -a0 + a2 - 2.0 * b0 + 2.0 * b2 - c0 + c2;
        float gy = -a0 - 2.0 * a1 - a2 + c0 + 2.0 * c1 + c2;
        if (abs(gx) + abs(gy) > peaking * 6.0)
            rgb = mix(rgb, vec3(0.0, 1.0, 0.0), 0.82);
    }
    fragColor = vec4(rgb * qt_Opacity, qt_Opacity);
}
