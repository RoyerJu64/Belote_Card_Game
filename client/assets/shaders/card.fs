// Cartes : papier vergé, vernis satiné et dorure à chaud (alpha de l'atlas).
centroid in vec3 worldPos;
centroid in vec3 normal;
centroid in vec2 uv;
centroid in vec2 local;
uniform sampler2D texBaked;    // atlas des cartes
uniform vec2 faceCell;         // case (colonne, ligne) du recto
uniform float held;            // 1 = carte tenue en main : éclairage plus doux
uniform float dim;             // 1 = carte injouable, estompée
uniform float cover;           // largeur recouverte par la voisine (ombre portée)
uniform float flash;           // éclat (carte gagnante)
out vec4 finalColor;

const vec2 GRID = vec2(8.0, 5.0);

void main() {
#ifdef MIRROR                   // variante à part : `discard` coûte le rejet précoce des pixels
    if (worldPos.y < RIM_Y) discard;
#endif
    vec3 N = normalize(normal);
    vec3 V = normalize(camPos - worldPos);
    vec3 paper = vec3(0.90, 0.85, 0.74);
    vec4 ink = vec4(paper, 1.0);
    // uv.x > 1 : verso ; uv.x < 0 : tranche.
    if (uv.x >= 0.0) {
        bool verso = uv.x > 1.5;
        vec2 t = verso ? vec2(uv.x - 2.0, uv.y) : uv;
        t = clamp(t, vec2(0.004), vec2(0.996));
        ink = texture(texBaked, ((verso ? vec2(0.0, 4.0) : faceCell) + t) / GRID, -0.6);
        ink.rgb = pow(ink.rgb, vec3(2.2));
    }
    float foil = 1.0 - ink.a;
    // Grain vergé du papier.
    vec2 g = local * 95.0;
    float fade = clamp(1.0 - fwidth(local.x) * 140.0, 0.0, 1.0);
    N = normalize(N + vec3(sin(g.x), 0.0, sin(g.y)) * 0.018 * fade);
    if (dot(N, V) < 0.0) N = -N;
    float ndv = max(dot(N, V), 0.0);

    vec3 L = normalize(LAMP - worldPos);
    float ndl = max(dot(N, L), 0.0);
    float lit = held > 0.5 ? 1.0 : lampVisibility(worldPos + N * 0.01, 0.035);
    float key = mix(ndl, 0.92 + 0.22 * ndl, held);
    vec3 light = LAMP_COLOR * vec3(1.0, 1.03, 1.10) * key * mix(0.16, 1.0, lit) * 0.92 + vec3(0.10, 0.10, 0.12);
    vec3 c = ink.rgb * light;

    vec3 R = reflect(-V, N);
    float F = 0.04 + 0.96 * pow(1.0 - ndv, 5.0);
    c = mix(c, c * 0.25, foil);
    vec3 gold = vec3(1.0, 0.72, 0.33);
    float grain = 0.85 + 0.3 * hash(floor(local * 240.0));
    float sweep = pow(0.5 + 0.5 * sin(dot(R, vec3(5.0, 3.0, 4.0)) + dot(local, vec2(1.6, 1.1))), 3.0);
    vec3 shine = envSample(R, 3.0) * 0.8 + LAMP_COLOR * (0.18 + 0.62 * sweep) * mix(0.35, 1.0, lit);
    c += foil * gold * shine * grain;
    c += envSample(R, 2.6) * F * (1.0 - foil) * 0.8 * mix(0.4, 1.0, lit);

    // Ombre douce laissée par la carte qui recouvre celle-ci dans l'éventail.
    if (cover > 0.0) {
        float d = (local.x + 0.45) - cover;
        c *= 1.0 - 0.42 * smoothstep(-0.13, 0.02, d);
    }
    c += c * flash * 0.45 + gold * flash * 0.05;
    float grey = dot(c, vec3(0.3, 0.55, 0.15));
    c = mix(c, vec3(grey) * vec3(0.42, 0.45, 0.52) + c * 0.12, dim * 0.72);
    finalColor = vec4(display(c), 1.0);
}
