// Verre et cognac : transparence simple, reflets francs.
centroid in vec3 worldPos;
centroid in vec3 normal;
centroid in vec2 uv;
uniform int liquid;
out vec4 finalColor;
void main() {
    vec3 N = normalize(normal);
    vec3 V = normalize(camPos - worldPos);
    if (dot(N, V) < 0.0) N = -N;
    float ndv = max(dot(N, V), 0.0);
    float F = 0.05 + 0.95 * pow(1.0 - ndv, 4.0);
    vec3 spec = envSample(reflect(-V, N), 0.6);
    if (liquid == 1) {
        vec3 amber = mix(vec3(0.07, 0.012, 0.001), vec3(0.27, 0.062, 0.004), pow(ndv, 1.2));
        amber *= N.y > 0.9 ? 1.5 : 1.0;
        finalColor = vec4(display(amber + spec * F * 0.5), 0.93);
        return;
    }
    vec3 c = spec * F * 1.3 + vec3(0.02, 0.025, 0.025);
    float a = clamp(F * 0.75 + dot(spec, vec3(0.33)) * 0.10 + 0.05, 0.0, 0.92);
    finalColor = vec4(display(c / max(a, 0.25) * 0.5), a);
}
