// Halo additif : disque (globes, poussières) ou contour de carte jouable.
centroid in vec3 worldPos;
centroid in vec2 uv;
centroid in vec2 local;
uniform vec4 color;
uniform int shape;             // 0 disque, 1 contour de carte
out vec4 finalColor;
void main() {
    float a;
    if (shape == 0) {
        float d = length(uv - 0.5) * 2.0;
        a = pow(max(1.0 - d, 0.0), 2.6);
    } else {
        vec2 q = abs(local) - vec2(0.45, 0.63) + 0.055;
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 0.055;
        a = d < 0.0 ? 1.0 : exp(-d * 17.0);
        a *= 0.82 + 0.18 * sin(time * 3.0 + local.y * 4.0 + local.x * 3.0);
        a *= smoothstep(0.30, 0.18, d);
    }
    finalColor = vec4(color.rgb * a * color.a, 1.0);
}
