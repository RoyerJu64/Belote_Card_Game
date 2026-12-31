// Morceaux partagés, insérés en tête de chaque fragment shader (voir Renderer.cpp).
#version 330
uniform sampler2D texEnv;      // panorama de la salle, encodé (v / 8)^(1/2.2)
uniform sampler2D texShadow;   // profondeur vue de la lampe
uniform mat4 lightVP;
uniform vec3 camPos;
uniform float time;
uniform int quality;           // 0 = léger, 1 = complet

const vec3 LAMP = vec3(0.0, 8.25, 0.0);
const vec3 LAMP_COLOR = vec3(1.0, 0.86, 0.66);
const float RIM_Y = 0.10;

float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }

vec3 envSample(vec3 d, float lod) {
    vec2 uv = vec2(atan(d.x, -d.z) / 6.2831853 + 0.5, acos(clamp(d.y, -1.0, 1.0)) / 3.14159265);
    // La lampe n'est pas une surface lumineuse dans le panorama : on l'ajoute ici.
    float k = max(dot(d, normalize(LAMP)), 0.0);
    float w = mix(3500.0, 60.0, clamp(lod / 6.0, 0.0, 1.0));
    vec3 lamp = LAMP_COLOR * pow(k, w) * mix(9.0, 2.2, clamp(lod / 6.0, 0.0, 1.0));
    return pow(textureLod(texEnv, uv, lod).rgb, vec3(2.2)) * 8.0 + lamp;
}

const vec2 TAPS[12] = vec2[](vec2(-0.326, -0.406), vec2(-0.840, -0.074), vec2(-0.696, 0.457),
    vec2(-0.203, 0.621), vec2(0.962, -0.195), vec2(0.473, -0.480), vec2(0.519, 0.767),
    vec2(0.185, -0.893), vec2(0.507, 0.064), vec2(0.896, 0.412), vec2(-0.322, -0.933), vec2(-0.792, -0.598));

// 1 = en pleine lumière. La pénombre s'élargit avec la hauteur de l'objet.
float lampVisibility(vec3 p, float bias) {
    vec4 c = lightVP * vec4(p, 1.0);
    vec3 q = c.xyz / c.w * 0.5 + 0.5;
    if (c.w <= 0.0 || any(lessThan(q.xy, vec2(0.002))) || any(greaterThan(q.xy, vec2(0.998)))) return 1.0;
    // Profondeur linéaire (near = 1, far = 12) : comparaisons en unités du monde.
    #define LIN(z) (24.0 / (13.0 - (2.0 * (z) - 1.0) * 11.0))
    float me = LIN(q.z);
    int n = quality > 0 ? 12 : 5;
    float a = hash(gl_FragCoord.xy) * 6.2831853;
    mat2 rot = mat2(cos(a), -sin(a), sin(a), cos(a));
    float blocker = 0.0, hits = 0.0;
    for (int i = 0; i < n; i += 2) {
        float d = LIN(texture(texShadow, q.xy + rot * TAPS[i] * 0.018).r);
        if (d < me - bias) { blocker += d; hits += 1.0; }
    }
    if (hits < 0.5) return 1.0;
    float gap = me - blocker / hits;
    float r = clamp(gap * 0.012, 0.0012, 0.018);
    float lit = 0.0;
    for (int i = 0; i < n; ++i)
        lit += LIN(texture(texShadow, q.xy + rot * TAPS[i] * r).r) < me - bias ? 0.0 : 1.0;
    return lit / float(n);
}

vec3 fresnel(vec3 f0, float ndv, float rough) {
    return f0 + (max(vec3(1.0 - rough), f0) - f0) * pow(1.0 - ndv, 5.0);
}

vec3 display(vec3 c) {
    c *= 1.12;
    c = clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), 0.0, 1.0);
    c = pow(c, vec3(1.0 / 2.2));
    return c + (hash(gl_FragCoord.xy + fract(time)) - 0.5) / 255.0; // tramage anti-bandes
}
