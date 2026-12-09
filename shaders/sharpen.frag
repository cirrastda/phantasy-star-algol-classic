#version 450 core
// Phantasy Star Algol Classic — Edge-Preserving Pixel Sharpen (CAS-inspired)

in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uSceneTex;
uniform vec2 uTexelSize;
uniform float uSharpenStrength; // 0.0 = off, 0.35 = default crisp pixel sharpen

void main() {
    vec4 center = texture(uSceneTex, vUV);
    if (uSharpenStrength <= 0.001) {
        FragColor = center;
        return;
    }
    vec3 n = texture(uSceneTex, vUV + vec2(0.0, -uTexelSize.y)).rgb;
    vec3 s = texture(uSceneTex, vUV + vec2(0.0,  uTexelSize.y)).rgb;
    vec3 e = texture(uSceneTex, vUV + vec2( uTexelSize.x, 0.0)).rgb;
    vec3 w = texture(uSceneTex, vUV + vec2(-uTexelSize.x, 0.0)).rgb;

    vec3 avg = 0.25 * (n + s + e + w);
    vec3 sharpened = center.rgb + (center.rgb - avg) * uSharpenStrength;
    FragColor = vec4(clamp(sharpened, 0.0, 1.0), center.a);
}
