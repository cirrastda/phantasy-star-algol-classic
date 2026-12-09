#version 450 core
// Phantasy Star Algol Classic — Cross-Generation Palette & Style Remapper
// Supports: Original (0), PS1 8-bit RGB222 (1), PS2 Early MD (2), PS4 Late MD (3), PS2 Remake (4)

in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uSceneTex;
uniform int uStyleMode;

vec3 quantizeRGB222(vec3 c) {
    // Master System 64-color palette (2 bits per channel)
    return floor(c * 3.0 + 0.5) / 3.0;
}

vec3 quantizeRGB333(vec3 c) {
    // Mega Drive 512-color space (3 bits per channel)
    return floor(c * 7.0 + 0.5) / 7.0;
}

void main() {
    vec4 color = texture(uSceneTex, vUV);
    vec3 rgb = color.rgb;

    if (uStyleMode == 1) {
        // PS1 (Master System 8-bit)
        rgb = quantizeRGB222(rgb);
    } else if (uStyleMode == 2) {
        // PS2 (Early 16-bit high-contrast cool sci-fi tone)
        rgb = quantizeRGB333(rgb * vec3(0.94, 0.98, 1.06));
    } else if (uStyleMode == 3) {
        // PS4 (Late 16-bit vibrant warm/deep contrast)
        rgb = quantizeRGB333(pow(rgb, vec3(0.95)) * vec3(1.04, 1.02, 0.98));
    } else if (uStyleMode == 4) {
        // PS2 Remake (Generation:2 crisp cel-like saturation boost)
        rgb = clamp(mix(vec3(dot(rgb, vec3(0.299, 0.587, 0.114))), rgb, 1.15), 0.0, 1.0);
    }

    FragColor = vec4(clamp(rgb, 0.0, 1.0), color.a);
}
