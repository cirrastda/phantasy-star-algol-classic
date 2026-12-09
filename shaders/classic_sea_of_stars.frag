#version 450 core
// Phantasy Star Algol Classic — "Classic" Graphic Style (Sea of Stars-inspired HD-2D Pixel Lighting)
// Preserves crisp integer-scaled pixel art while layering pixel-locked 2D normal lighting,
// selective emissive bloom, rim light, and planetary atmospheric grading.

in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uAlbedoTex;      // Crisp VDP composited pixel layer
uniform sampler2D uEmissiveTex;    // Magic / photon blades / sci-fi terminals mask
uniform vec2 uNativeResolution;    // e.g. 256x192 (SMS) or 320x224 (MD)
uniform vec3 uSunDirection;        // Normalized directional light for current Algol planet
uniform vec3 uAmbientColor;        // Planetary ambient tint (Palma / Motavia / Dezoris)
uniform vec3 uSunColor;            // Warm or glacial directional key light
uniform float uBloomStrength;      // Selective emissive glow strength

float luma(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}

// Derive pixel-locked synthetic 2D normal from luminance gradient on the native pixel grid
vec3 computePixelLockedNormal(vec2 snappedUV, vec2 texel) {
    float cL = luma(texture(uAlbedoTex, snappedUV - vec2(texel.x, 0.0)).rgb);
    float cR = luma(texture(uAlbedoTex, snappedUV + vec2(texel.x, 0.0)).rgb);
    float cD = luma(texture(uAlbedoTex, snappedUV - vec2(0.0, texel.y)).rgb);
    float cU = luma(texture(uAlbedoTex, snappedUV + vec2(0.0, texel.y)).rgb);
    return normalize(vec3((cL - cR) * 1.75, (cD - cU) * 1.75, 1.0));
}

void main() {
    vec2 texel = 1.0 / uNativeResolution;
    // Snap UVs to native pixel centers so lighting stays strictly pixel-locked (Sea of Stars look)
    vec2 snappedUV = (floor(vUV * uNativeResolution) + 0.5) * texel;

    vec4 albedo = texture(uAlbedoTex, snappedUV);
    vec3 emissive = texture(uEmissiveTex, snappedUV).rgb;

    vec3 normal = computePixelLockedNormal(snappedUV, texel);
    float ndotl = clamp(dot(normal, normalize(uSunDirection)), 0.0, 1.0);
    float rim = pow(1.0 - clamp(normal.z, 0.0, 1.0), 2.0) * 0.22;

    vec3 lit = albedo.rgb * (uAmbientColor + uSunColor * (0.35 + 0.65 * ndotl)) + uSunColor * rim;
    vec3 finalColor = lit + emissive * uBloomStrength;

    FragColor = vec4(clamp(finalColor, 0.0, 1.0), albedo.a);
}
