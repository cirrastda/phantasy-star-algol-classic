#version 450 core
// Phantasy Star Algol Classic — CRT Scanlines Post-Process Filter

in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uSceneTex;
uniform vec2 uOutputResolution;
uniform float uScanlineIntensity; // 0.0 = off, 0.15 = subtle, 0.30 = classic, 0.45 = strong

void main() {
    vec4 color = texture(uSceneTex, vUV);
    if (uScanlineIntensity <= 0.001) {
        FragColor = color;
        return;
    }
    float scan = sin(vUV.y * uOutputResolution.y * 3.14159265);
    float mask = 1.0 - uScanlineIntensity * (0.5 - 0.5 * scan);
    // Slight brightness compensation so scanlines stay vivid
    float boost = 1.0 + uScanlineIntensity * 0.25;
    FragColor = vec4(clamp(color.rgb * mask * boost, 0.0, 1.0), color.a);
}
