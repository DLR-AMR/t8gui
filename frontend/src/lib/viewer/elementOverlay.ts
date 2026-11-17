// What the viewport draws over the selected element: its faces, each in the color of its number, and optionally its
// local coordinate system. Drawn on top of the mesh, since the element is mostly inside of it.

import * as THREE from 'three';
import { Line2 } from 'three/addons/lines/Line2.js';
import { LineGeometry } from 'three/addons/lines/LineGeometry.js';
import { LineMaterial } from 'three/addons/lines/LineMaterial.js';
import { ECLASS_NAMES, type ElementDetails } from '../api/types';
import { AXIS_COLORS, faceColor, type Theme } from './colormaps';

/** The order in which the four corners of a quadrilateral face (given in t8code's z-order) run around it. */
const QUAD_LOOP = [0, 1, 3, 2];

function line(points: THREE.Vector3[], color: THREE.Color, width: number): Line2 {
  const geometry = new LineGeometry();
  geometry.setPositions(points.flatMap((p) => p.toArray()));
  const material = new LineMaterial({ color, linewidth: width, depthTest: false, transparent: true });
  const result = new Line2(geometry, material);
  result.renderOrder = 20;
  return result;
}

/** The overlay of the element of \a details. \a offset is the world origin of the scene. */
export function buildElementOverlay(details: ElementDetails, showFrame: boolean, theme: Theme, offset: THREE.Vector3): THREE.Group {
  const group = new THREE.Group();
  const point = (p: number[]) => new THREE.Vector3(p[0], p[1], p[2]).sub(offset);
  const shape = ECLASS_NAMES.indexOf(details.shape);
  (details.face_corners ?? []).forEach((ids, face) => {
    const color = new THREE.Color().setStyle(faceColor(shape, face, theme), THREE.SRGBColorSpace);
    const loop = (ids.length === 4 ? QUAD_LOOP : ids.map((_, i) => i)).map((i) => point(details.corners[ids[i]]));
    if (loop.length === 1) return;
    if (loop.length > 2) {
      const geometry = new THREE.BufferGeometry().setFromPoints(loop);
      geometry.setIndex(loop.slice(2).flatMap((_, i) => [0, i + 1, i + 2]));
      const fill = new THREE.Mesh(geometry, new THREE.MeshBasicMaterial({ color, transparent: true, opacity: 0.4, side: THREE.DoubleSide, depthTest: false, depthWrite: false }));
      fill.renderOrder = 19;
      group.add(fill);
    }
    group.add(line(loop.length > 2 ? [...loop, loop[0]] : loop, color, 3));
  });
  if (showFrame) {
    const [origin, ...ends] = details.frame.map(point);
    ends.forEach((end, axis) => group.add(line([origin, end], new THREE.Color(AXIS_COLORS[axis]), 4)));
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
