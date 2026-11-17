// What the viewport draws over the selected element: the face picked in the inspector, and optionally a small
// indicator of its local axes. Drawn on top of the mesh, since the element is mostly inside of it.

import * as THREE from 'three';
import { Line2 } from 'three/addons/lines/Line2.js';
import { LineGeometry } from 'three/addons/lines/LineGeometry.js';
import { LineMaterial } from 'three/addons/lines/LineMaterial.js';
import type { ElementDetails } from '../api/types';
import { AXIS_COLORS } from './colormaps';

/** The order in which the four corners of a quadrilateral face (given in t8code's z-order) run around it. */
const QUAD_LOOP = [0, 1, 3, 2];

/** Length of the axis arrows relative to the mean length of the element's axes. */
const ARROW_SCALE = 0.3;

function line(points: THREE.Vector3[], color: THREE.Color, width: number): Line2 {
  const geometry = new LineGeometry();
  geometry.setPositions(points.flatMap((p) => p.toArray()));
  const material = new LineMaterial({ color, linewidth: width, depthTest: false, transparent: true });
  const result = new Line2(geometry, material);
  result.renderOrder = 20;
  return result;
}

/** An arrow from \a origin along the unit vector \a direction. */
function arrow(origin: THREE.Vector3, direction: THREE.Vector3, length: number, color: THREE.Color): THREE.Group {
  const group = new THREE.Group();
  const headLength = 0.3 * length;
  const tip = origin.clone().addScaledVector(direction, length);
  group.add(line([origin, tip.clone().addScaledVector(direction, -headLength)], color, 3));
  const head = new THREE.Mesh(
    new THREE.ConeGeometry(0.12 * length, headLength, 12),
    new THREE.MeshBasicMaterial({ color, depthTest: false, depthWrite: false }),
  );
  head.position.copy(tip).addScaledVector(direction, -headLength / 2);
  head.quaternion.setFromUnitVectors(new THREE.Vector3(0, 1, 0), direction);
  head.renderOrder = 21;
  group.add(head);
  return group;
}

/** The overlay of the element of \a details: the outline of \a face (if not null) in \a selection's color, and with
 * \a showFrame the axes of its local coordinate system. \a offset is the world origin of the scene. */
export function buildElementOverlay(
  details: ElementDetails,
  face: number | null,
  showFrame: boolean,
  selection: string,
  offset: THREE.Vector3,
): THREE.Group {
  const group = new THREE.Group();
  const point = (p: number[]) => new THREE.Vector3(p[0], p[1], p[2]).sub(offset);
  const ids = face === null ? undefined : details.face_corners?.[face];
  if (ids && ids.length > 1) {
    const color = new THREE.Color().setStyle(selection, THREE.SRGBColorSpace);
    const loop = (ids.length === 4 ? QUAD_LOOP : ids.map((_, i) => i)).map((i) => point(details.corners[ids[i]]));
    group.add(line(loop.length > 2 ? [...loop, loop[0]] : loop, color, 5));
  }
  if (showFrame && details.frame.length > 1) {
    const [origin, ...ends] = details.frame.map(point);
    const axes = ends.map((end) => end.clone().sub(origin));
    const length = (ARROW_SCALE * axes.reduce((sum, axis) => sum + axis.length(), 0)) / axes.length;
    const center = point(details.centroid);
    axes.forEach((axis, i) => {
      if (axis.lengthSq() === 0) return;
      group.add(arrow(center, axis.normalize(), length, new THREE.Color(AXIS_COLORS[i])));
    });
  }
  return group;
}

/** Tell the line materials of the overlay the size of the view in pixels. */
export function setOverlayResolution(group: THREE.Group, width: number, height: number) {
  group.traverse((object) => {
    if (object instanceof Line2) object.material.resolution.set(width, height);
  });
}

export function disposeOverlay(group: THREE.Group) {
  group.traverse((object) => {
    if (object instanceof THREE.Mesh || object instanceof Line2) {
      object.geometry.dispose();
      (object.material as THREE.Material).dispose();
    }
  });
}
