// Décor : éclairage précalculé par Blender + reflets temps réel.
centroid in vec3 worldPos;
centroid in vec3 normal;
centroid in vec2 uv;
uniform sampler2D texBaked;    // encodé (v / 2)^(1/2.2)
uniform sampler2D texMirror;   // rendu de la salle vue depuis « sous » la table
uniform vec2 screenSize;
uniform vec3 tint;             // couleur propre des métaux, des émaux…
uniform float rough;
uniform float metal;
uniform float coat;            // intensité du vernis
uniform float gain;            // étalonnage de la lumière cuite
uniform int kind;              // 0 normal, 1 feutre, 2 vernis plan de la table, 3 lumineux, 4 accessoire non cuit
out vec4 finalColor;

void main() {
#ifdef MIRROR                   // variante à part : `discard` coûte le rejet précoce des pixels
    if (worldPos.y < RIM_Y) discard;
#endif
    vec3 N = normalize(normal);
    vec3 V = normalize(camPos - worldPos);
    if (dot(N, V) < 0.0) N = -N;
    float ndv = max(dot(N, V), 0.0);

    vec3 base;
    if (kind == 4) {
        vec3 L = LAMP - worldPos;
        float ndl = max(dot(N, normalize(L)), 0.0);
        base = tint * (0.10 + 0.75 * ndl) * LAMP_COLOR;
    } else {
        base = pow(texture(texBaked, uv).rgb, vec3(2.2)) * 2.0;
        if (kind != 3) base = pow(base * gain, vec3(1.12)) * 1.12;
    }
    if (kind == 3) { finalColor = vec4(display(base * 1.5), 1.0); return; }

    float lit = 1.0;
    if (worldPos.y > -0.6 && dot(worldPos.xz, worldPos.xz) < 34.0 && N.y > 0.0) {
        lit = lampVisibility(worldPos, 0.03);
        base *= mix(vec3(0.20, 0.22, 0.27), vec3(1.0), lit);
    }

    if (kind == 1) {           // feutre : fibres et léger duvet rasant
        float w = max(fwidth(worldPos.x), fwidth(worldPos.z));
        float fade = clamp(1.0 - w * 26.0, 0.0, 1.0);
        vec2 g = worldPos.xz * 34.0;
        float fib = hash(floor(g * vec2(1.0, 2.7))) * 0.6 + hash(floor(g.yx * vec2(1.3, 3.1)) + 7.0) * 0.4;
        base *= 1.0 + (fib - 0.5) * 0.24 * fade;
        base += base * pow(1.0 - ndv, 3.0) * 0.6;
        finalColor = vec4(display(base), 1.0);
        return;
    }

    if (coat <= 0.0) { finalColor = vec4(display(base), 1.0); return; }

    vec3 f0 = mix(vec3(0.045), tint, metal);
    // Une forte courbure à l'écran équivaut à une surface plus mate : sans cela,
    // les tubes fins (chaises) scintillent sur leur contour.
    float r = clamp(rough + length(fwidth(N)) * 0.9, 0.0, 1.0);
    vec3 F = min(fresnel(f0, ndv, r), mix(vec3(0.42), vec3(1.0), metal));
    vec3 R = reflect(-V, N);
    vec3 spec = envSample(R, r * 7.0);
#ifndef MIRROR
    if (kind == 2 && N.y > 0.96) {
        if (quality == 0) {    // mode léger : pas de passe de reflet, le panorama suffit
            finalColor = vec4(display(base + envSample(R, 1.2) * max(F * 1.6, vec3(0.08)) * mix(0.45, 1.0, lit)), 1.0);
            return;
        }
        // Vernis miroir : vraie réflexion plane, à peine troublée par le fil du bois.
        vec2 s = gl_FragCoord.xy / screenSize;
        float ripple = dot(base, vec3(0.5)) * 0.006;
        vec3 m = vec3(0.0);
        float b = 0.0016;
        m += texture(texMirror, s + vec2(ripple, 0.0)).rgb * 2.0;
        m += texture(texMirror, s + vec2(b + ripple, b)).rgb + texture(texMirror, s + vec2(-b, b)).rgb;
        m += texture(texMirror, s + vec2(b, -b)).rgb + texture(texMirror, s + vec2(-b, -b * 2.0)).rgb;
        spec = pow(m / 6.0, vec3(2.2)) * 1.5 + envSample(R, 1.0) * 0.12;
        F = max(F * 2.2, vec3(0.10));
    }
#endif
    // La lumière cuite sert d'occultation : un métal dans l'ombre ne brille pas.
    float occ = kind == 4 ? 1.0 : clamp(dot(base, vec3(1.6)) + 0.30, 0.0, 1.0);
    vec3 c = base * mix(1.0, 0.45, metal) + spec * F * coat * mix(1.0, occ, metal) * mix(0.45, 1.0, lit);
    finalColor = vec4(display(c), 1.0);
}
