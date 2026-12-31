#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
uniform mat4 mvp;
uniform mat4 matModel;
uniform float bend;            // cintrage des cartes (0 pour le reste)
// `centroid` : sans lui, l'anticrénelage extrapole ces valeurs hors du triangle et
// sème des pixels brillants le long des silhouettes.
centroid out vec3 worldPos;
centroid out vec3 normal;
centroid out vec2 uv;
centroid out vec2 local;
void main() {
    vec3 p = vertexPosition;
    vec3 n = vertexNormal;
    p.y -= bend * p.x * p.x;
    n = normalize(n + vec3(2.0 * bend * p.x * n.y, 0.0, 0.0));
    local = vertexPosition.xz;
    worldPos = (matModel * vec4(p, 1.0)).xyz;
    normal = mat3(matModel) * n;
    uv = vertexTexCoord;
    gl_Position = mvp * vec4(p, 1.0);
}
