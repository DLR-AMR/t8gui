// ParaView-like camera control: free (trackball) rotation about a pivot, panning in the view plane, dolly
// towards the cursor. Works for perspective and orthographic cameras; the viewer decides which mouse action
// maps to which operation.

import * as THREE from 'three';

export class CameraController {
  readonly pivot = new THREE.Vector3();
  /** Radius of the scene, used for clipping planes and default distances. */
  sceneRadius = 1;
  /** In 2D mode rotation is disabled. */
  lock2d = false;

  constructor(
    public perspective: THREE.PerspectiveCamera,
    public orthographic: THREE.OrthographicCamera,
    public usePerspective = true,
  ) {}

  get camera(): THREE.PerspectiveCamera | THREE.OrthographicCamera {
    return this.usePerspective ? this.perspective : this.orthographic;
  }

  get distance(): number {
    return this.perspective.position.distanceTo(this.pivot);
  }

  /** Keep the orthographic camera aligned with the perspective one (which carries position and orientation). */
  sync(aspect: number) {
    const p = this.perspective;
    p.aspect = aspect;
    const radius = Math.max(this.sceneRadius, 1e-12);
    const distance = Math.max(this.distance, 1e-12);
    p.near = Math.max(distance - 3 * radius, distance * 1e-4, radius * 1e-5);
    p.far = distance + 3 * radius;
    p.updateProjectionMatrix();
    const o = this.orthographic;
    o.position.copy(p.position);
    o.quaternion.copy(p.quaternion);
    o.up.copy(p.up);
    const halfHeight = distance * Math.tan(THREE.MathUtils.degToRad(p.fov / 2));
    o.left = -halfHeight * aspect;
    o.right = halfHeight * aspect;
    o.top = halfHeight;
    o.bottom = -halfHeight;
    o.near = -3 * radius - distance;
    o.far = distance + 3 * radius;
    o.zoom = 1;
    o.updateProjectionMatrix();
  }

  /** Rotate by a mouse movement (pixels) relative to the viewport height. */
  rotate(dx: number, dy: number, height: number) {
    if (this.lock2d) return;
    const camera = this.perspective;
    const angle = (2 * Math.PI) / Math.max(height, 1);
    const right = new THREE.Vector3().setFromMatrixColumn(camera.matrixWorld, 0).normalize();
    const up = camera.up.clone().normalize();
    const q = new THREE.Quaternion()
      .setFromAxisAngle(up, -dx * angle)
      .multiply(new THREE.Quaternion().setFromAxisAngle(right, -dy * angle));
    const offset = camera.position.clone().sub(this.pivot).applyQuaternion(q);
    camera.position.copy(this.pivot).add(offset);
    camera.up.applyQuaternion(q).normalize();
    camera.lookAt(this.pivot);
    camera.updateMatrixWorld();
  }

  /** Roll about the view direction (ctrl + rotate). */
  roll(dx: number, height: number) {
    if (this.lock2d) return;
    const camera = this.perspective;
    const forward = this.pivot.clone().sub(camera.position).normalize();
    camera.up.applyAxisAngle(forward, (dx * 2 * Math.PI) / Math.max(height, 1)).normalize();
    camera.lookAt(this.pivot);
    camera.updateMatrixWorld();
  }

  /** World units per pixel at the pivot depth. */
  private unitsPerPixel(height: number) {
    const p = this.perspective;
    return (2 * this.distance * Math.tan(THREE.MathUtils.degToRad(p.fov / 2))) / Math.max(height, 1);
  }

  pan(dx: number, dy: number, height: number) {
    const camera = this.perspective;
    const scale = this.unitsPerPixel(height);
    const right = new THREE.Vector3().setFromMatrixColumn(camera.matrixWorld, 0).normalize();
    const up = new THREE.Vector3().setFromMatrixColumn(camera.matrixWorld, 1).normalize();
    const shift = right.multiplyScalar(-dx * scale).add(up.multiplyScalar(dy * scale));
    camera.position.add(shift);
    this.pivot.add(shift);
    camera.updateMatrixWorld();
  }

  /** Move towards the pivot by \a factor (<1 closer). If a cursor position (NDC) is given, the point under the
   * cursor stays fixed. */
  dolly(factor: number, cursor?: THREE.Vector2) {
    const camera = this.perspective;
    const minimum = this.sceneRadius * 1e-6;
    let anchorBefore: THREE.Vector3 | null = null;
    if (cursor) anchorBefore = this.pointOnPivotPlane(cursor);
    const offset = camera.position.clone().sub(this.pivot).multiplyScalar(factor);
    if (offset.length() < minimum) offset.setLength(minimum);
    camera.position.copy(this.pivot).add(offset);
    camera.updateMatrixWorld();
    if (anchorBefore && cursor) {
      const anchorAfter = this.pointOnPivotPlane(cursor);
      const shift = anchorBefore.sub(anchorAfter);
      camera.position.add(shift);
      this.pivot.add(shift);
      camera.updateMatrixWorld();
    }
  }

  /** The point at normalized device coordinates on the plane through the pivot facing the camera. */
  private pointOnPivotPlane(ndc: THREE.Vector2): THREE.Vector3 {
    const camera = this.perspective;
    camera.updateMatrixWorld();
    camera.updateProjectionMatrix();
    const forward = this.pivot.clone().sub(camera.position).normalize();
    const plane = new THREE.Plane().setFromNormalAndCoplanarPoint(forward, this.pivot);
    const ray = new THREE.Raycaster();
    ray.setFromCamera(ndc, this.usePerspective ? camera : this.orthographic);
    const hit = new THREE.Vector3();
    return ray.ray.intersectPlane(plane, hit) ?? this.pivot.clone();
  }

  /** Look at a bounding box from the current direction, so that it fills \a fill of the view's width or height,
   * whichever limits it. \a aspect is the view's width over its height. */
  fit(box: THREE.Box3, aspect: number, fill = 0.8) {
    const camera = this.perspective;
    const center = box.getCenter(new THREE.Vector3());
    this.sceneRadius = Math.max(box.getBoundingSphere(new THREE.Sphere()).radius, 1e-9);
    const direction = camera.position.clone().sub(this.pivot);
    if (direction.lengthSq() === 0) direction.set(1, 0.8, 1.2);
    direction.normalize();
    // The camera's axes when it looks at the center from this direction.
    camera.position.copy(center).add(direction);
    camera.lookAt(center);
    camera.updateMatrixWorld();
    const right = new THREE.Vector3().setFromMatrixColumn(camera.matrixWorld, 0);
    const up = new THREE.Vector3().setFromMatrixColumn(camera.matrixWorld, 1);
    const tanHeight = Math.tan(THREE.MathUtils.degToRad(camera.fov / 2)) * fill;
    const tanWidth = tanHeight * aspect;
    // The smallest distance at which every corner of the box is inside the filled part of the view. A corner nearer
    // to the camera appears larger; the orthographic camera (see sync) shows the box at the distance of the center.
    let distance = 0;
    const corner = new THREE.Vector3();
    for (let i = 0; i < 8; ++i) {
      corner.set(i & 1 ? box.max.x : box.min.x, i & 2 ? box.max.y : box.min.y, i & 4 ? box.max.z : box.min.z).sub(center);
      const towards = this.usePerspective ? corner.dot(direction) : 0;
      const needed = Math.max(Math.abs(corner.dot(right)) / tanWidth, Math.abs(corner.dot(up)) / tanHeight);
      distance = Math.max(distance, towards + needed);
    }
    distance = Math.max(distance, this.sceneRadius * 1e-3);
    this.pivot.copy(center);
    camera.position.copy(center).add(direction.multiplyScalar(distance));
    camera.lookAt(center);
    camera.updateMatrixWorld();
  }

  /** Look along \a direction (from the camera towards the pivot) with the given up vector. */
  setView(direction: THREE.Vector3, up: THREE.Vector3) {
    const camera = this.perspective;
    const distance = this.distance || this.sceneRadius * 3;
    camera.position.copy(this.pivot).addScaledVector(direction.clone().normalize(), -distance);
    camera.up.copy(up).normalize();
    camera.lookAt(this.pivot);
    camera.updateMatrixWorld();
  }

  /** Rotate about \a point from now on and turn the view towards it. */
  setPivot(point: THREE.Vector3) {
    const camera = this.perspective;
    this.pivot.copy(point);
    camera.lookAt(point);
    camera.updateMatrixWorld();
  }
}
