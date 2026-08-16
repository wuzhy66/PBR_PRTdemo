#version 330 core

layout(location = 0) out vec4 FragColor;

uniform sampler2D sourceImage;
uniform bool applyDisplayTransform;

vec3 linearToSrgb(vec3 linearColor)
{
    linearColor = max(linearColor, vec3(0.0));
    vec3 low = 12.92 * linearColor;
    vec3 high = 1.055 * pow(linearColor, vec3(1.0 / 2.4)) - 0.055;
    return mix(low, high, step(vec3(0.0031308), linearColor));
}

void main()
{
    // Destination pixel (x,y) 对应 source 的固定 2x2 texel block；四个 texel center
    // 等价于 low-resolution pixel 内的 (0.25,0.25)、(0.75,0.25)、
    // (0.25,0.75)、(0.75,0.75) subpixel sample。
    ivec2 base = ivec2(gl_FragCoord.xy) * 2;
    vec3 linear = (
        texelFetch(sourceImage, base + ivec2(0, 0), 0).rgb +
        texelFetch(sourceImage, base + ivec2(1, 0), 0).rgb +
        texelFetch(sourceImage, base + ivec2(0, 1), 0).rgb +
        texelFetch(sourceImage, base + ivec2(1, 1), 0).rgb
    ) * 0.25;
    if (applyDisplayTransform)
        linear = linearToSrgb(linear / (linear + vec3(1.0)));
    FragColor = vec4(linear, 1.0);
}
