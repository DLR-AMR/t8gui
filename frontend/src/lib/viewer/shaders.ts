// GLSL 3 shaders for the mesh. Cell colors live in an RGBA8 texture indexed by the integer cell id, so
// recoloring never touches the geometry. Normals come from screen-space derivatives: the vertex order of
// t8code's simplices alternates, so nothing here depends on face orientation.

import * as THREE from 'three';

const surfaceVertex = /* glsl */ `
precision highp float;
precision highp int;
uniform mat4 modelViewMatrix;
uniform mat4 projectionMatrix;
uniform sampler2D cellColors;
uniform int textureWidth;
in vec3 position;
in uint cellId;
in vec4 edgeDistance;
flat out vec4 vColor;
out vec4 vEdge;
out vec3 vViewPosition;
void main() {
  int id = int(cellId);
  vColor = texelFetch(cellColors, ivec2(id % textureWidth, id / textureWidth), 0);
  vEdge = edgeDistance;
  vec4 mv = modelViewMatrix * vec4(position, 1.0);
  vViewPosition = mv.xyz;
  gl_Position = projectionMatrix * mv;
}`;

const surfaceFragment = /* glsl */ `
precision highp float;
uniform vec3 edgeColor;
uniform vec3 selectionColor;
uniform float edgeWidth;
uniform float showEdges;
uniform float opacity;
uniform float ambient;
flat in vec4 vColor;
in vec4 vEdge;
in vec3 vViewPosition;
out vec4 fragColor;
void main() {
  vec3 normal = normalize(cross(dFdx(vViewPosition), dFdy(vViewPosition)));
  // Two-sided: the side facing the camera counts, whatever the vertex order of the face.
  if (normal.z < 0.0) normal = -normal;
  // A key light up and to the left of the camera, like ParaView's light kit, so faces at different angles get
  // different shades. Scaled so that a face looking straight at the camera keeps its full color.
  const vec3 keyLight = normalize(vec3(-0.35, 0.45, 1.0));
  float diffuse = clamp(dot(normal, keyLight) / keyLight.z, 0.0, 1.0);
  vec3 color = vColor.rgb * (ambient + (1.0 - ambient) * diffuse) + vec3(0.06 * pow(diffuse, 24.0));
  bool selected = vColor.a > 0.5;
  if (selected) {
    // Diagonal stripes: a selection cue that does not rely on hue.
    float stripe = step(0.5, fract((gl_FragCoord.x + gl_FragCoord.y) / 9.0));
    color = mix(color, selectionColor, 0.5 + 0.25 * stripe);
  }
  // Distance to the nearest edge in pixels: each component is zero on one edge of the face and grows linearly
  // across it, so dividing it by the length of its screen-space gradient gives the distance to that edge.
  vec4 gradient = sqrt(dFdx(vEdge) * dFdx(vEdge) + dFdy(vEdge) * dFdy(vEdge));
  vec4 pixels = vEdge / max(gradient, vec4(1e-6));
  float d = min(min(pixels.x, pixels.y), min(pixels.z, pixels.w));
  // Lines are edgeWidth pixels wide, with a one-pixel antialiasing ramp centered on their border. They keep this
  // width however small the faces get, so finely refined regions take on the edge color, as in ParaView.
  float halfWidth = 0.5 * (selected ? max(edgeWidth, 2.0) : edgeWidth);
  float edge = 1.0 - smoothstep(halfWidth - 0.5, halfWidth + 0.5, d);
  color = mix(color, selected ? selectionColor : edgeColor, selected ? edge : showEdges * edge);
  fragColor = vec4(color, opacity);
}`;

const lineVertex = /* glsl */ `
precision highp float;
precision highp int;
uniform mat4 modelViewMatrix;
uniform mat4 projectionMatrix;
uniform sampler2D cellColors;
uniform int textureWidth;
uniform float useCellColors;
uniform vec3 solidColor;
uniform float pointSize;
in vec3 position;
in uint cellId;
flat out vec4 vColor;
void main() {
  int id = int(cellId);
  vec4 c = texelFetch(cellColors, ivec2(id % textureWidth, id / textureWidth), 0);
  vColor = useCellColors > 0.5 ? c : vec4(solidColor, c.a);
  gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
  gl_PointSize = pointSize;
}`;

const lineFragment = /* glsl */ `
precision highp float;
uniform vec3 selectionColor;
uniform float opacity;
flat in vec4 vColor;
out vec4 fragColor;
void main() {
  fragColor = vec4(vColor.a > 0.5 ? selectionColor : vColor.rgb, opacity);
}`;

const pickVertex = /* glsl */ `
precision highp float;
precision highp int;
uniform mat4 modelViewMatrix;
uniform mat4 projectionMatrix;
uniform float pointSize;
in vec3 position;
in uint cellId;
flat out uint vCell;
void main() {
  vCell = cellId;
  gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
  gl_PointSize = pointSize;
}`;

const pickFragment = /* glsl */ `
precision highp float;
precision highp int;
uniform uint pickBase;
flat in uint vCell;
out vec4 fragColor;
void main() {
  uint id = pickBase + vCell + 1u;
  fragColor = vec4(float(id & 255u), float((id >> 8) & 255u), float((id >> 16) & 255u), float(id >> 24)) / 255.0;
}`;

// The arrows of the Vectors representation: one instance of an arrow along +y, 1 long and centered on the origin, per
// cell. The vertex shader turns it towards the cell's vector and scales it to the vector's length times `scale`.
const arrowTransform = /* glsl */ `
uniform mat4 modelViewMatrix;
uniform mat4 projectionMatrix;
uniform mat3 normalMatrix;
uniform float scale;
in vec3 position;
in vec3 normal;
in vec3 center;
in vec3 vector;
in uint cellId;
/** Place the arrow; false for a vector that has become 0 in single precision, which gets no arrow. */
bool placeArrow(out vec3 viewNormal) {
  float magnitude = length(vector);
  if (magnitude == 0.0) {
    gl_Position = vec4(0.0, 0.0, 2.0, 1.0); // beyond the far plane
    return false;
  }
  vec3 axis = vector / magnitude;
  vec3 side = normalize(cross(abs(axis.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), axis));
  mat3 turn = mat3(side, axis, cross(side, axis));
  viewNormal = normalize(normalMatrix * (turn * normal));
  gl_Position = projectionMatrix * modelViewMatrix * vec4(center + turn * position * (magnitude * scale), 1.0);
  return true;
}`;

const arrowVertex = /* glsl */ `
precision highp float;
precision highp int;
uniform sampler2D cellColors;
uniform int textureWidth;
${arrowTransform}
flat out vec4 vColor;
out vec3 vNormal;
void main() {
  int id = int(cellId);
  vColor = texelFetch(cellColors, ivec2(id % textureWidth, id / textureWidth), 0);
  placeArrow(vNormal);
}`;

const arrowFragment = /* glsl */ `
precision highp float;
uniform vec3 selectionColor;
uniform float opacity;
uniform float ambient;
flat in vec4 vColor;
in vec3 vNormal;
out vec4 fragColor;
void main() {
  // The light of the surface shader.
  const vec3 keyLight = normalize(vec3(-0.35, 0.45, 1.0));
  float diffuse = clamp(dot(normalize(vNormal), keyLight) / keyLight.z, 0.0, 1.0);
  vec3 base = vColor.a > 0.5 ? selectionColor : vColor.rgb;
  fragColor = vec4(base * (ambient + (1.0 - ambient) * diffuse) + vec3(0.06 * pow(diffuse, 24.0)), opacity);
}`;

const arrowPickVertex = /* glsl */ `
precision highp float;
precision highp int;
${arrowTransform}
flat out uint vCell;
void main() {
  vCell = cellId;
  vec3 viewNormal;
  placeArrow(viewNormal);
}`;

export function surfaceMaterial(colors: THREE.DataTexture): THREE.RawShaderMaterial {
  return new THREE.RawShaderMaterial({
    glslVersion: THREE.GLSL3,
    vertexShader: surfaceVertex,
    fragmentShader: surfaceFragment,
    side: THREE.DoubleSide,
    uniforms: {
      cellColors: { value: colors },
      textureWidth: { value: colors.image.width },
      edgeColor: { value: new THREE.Color(0x222222) },
      selectionColor: { value: new THREE.Color(0xffffff) },
      edgeWidth: { value: 1.2 },
      showEdges: { value: 1 },
      opacity: { value: 1 },
      ambient: { value: 0.55 },
    },
    polygonOffset: true,
    polygonOffsetFactor: 1,
    polygonOffsetUnits: 1,
  });
}

export function lineMaterial(colors: THREE.DataTexture): THREE.RawShaderMaterial {
  return new THREE.RawShaderMaterial({
    glslVersion: THREE.GLSL3,
    vertexShader: lineVertex,
    fragmentShader: lineFragment,
    uniforms: {
      cellColors: { value: colors },
      textureWidth: { value: colors.image.width },
      useCellColors: { value: 1 },
      solidColor: { value: new THREE.Color(0x222222) },
      selectionColor: { value: new THREE.Color(0xffffff) },
      pointSize: { value: 6 },
      opacity: { value: 1 },
    },
  });
}

export function pickMaterial(pointSize = 6): THREE.RawShaderMaterial {
  return new THREE.RawShaderMaterial({
    glslVersion: THREE.GLSL3,
    vertexShader: pickVertex,
    fragmentShader: pickFragment,
    side: THREE.DoubleSide,
    uniforms: { pickBase: { value: 0 }, pointSize: { value: pointSize } },
  });
}

export function arrowMaterial(colors: THREE.DataTexture): THREE.RawShaderMaterial {
  return new THREE.RawShaderMaterial({
    glslVersion: THREE.GLSL3,
    vertexShader: arrowVertex,
    fragmentShader: arrowFragment,
    uniforms: {
      cellColors: { value: colors },
      textureWidth: { value: colors.image.width },
      selectionColor: { value: new THREE.Color(0xffffff) },
      scale: { value: 1 },
      opacity: { value: 1 },
      ambient: { value: 0.55 },
    },
  });
}

export function arrowPickMaterial(): THREE.RawShaderMaterial {
  return new THREE.RawShaderMaterial({
    glslVersion: THREE.GLSL3,
    vertexShader: arrowPickVertex,
    fragmentShader: pickFragment,
    uniforms: { pickBase: { value: 0 }, scale: { value: 1 } },
  });
}

/** Width of the cell color textures; ids are mapped to (id % width, id / width). */
export const COLOR_TEXTURE_WIDTH = 4096;

export function createColorTexture(numCells: number): THREE.DataTexture {
  const height = Math.max(1, Math.ceil(numCells / COLOR_TEXTURE_WIDTH));
  const data = new Uint8Array(COLOR_TEXTURE_WIDTH * height * 4);
  const texture = new THREE.DataTexture(data, COLOR_TEXTURE_WIDTH, height, THREE.RGBAFormat, THREE.UnsignedByteType);
  texture.minFilter = THREE.NearestFilter;
  texture.magFilter = THREE.NearestFilter;
  texture.generateMipmaps = false;
  texture.needsUpdate = true;
  return texture;
}
