import * as THREE from 'three';
import { CONFIG } from '../core/config.js';
import { intersectsBlockCollision } from '../engine/collision-shapes.js';
import {
  PLAYER_PHYSICS,
  chooseStepUpSurface,
  getStepFootSamples,
  horizontalAcceleration,
  integrateHorizontal,
  integrateVertical,
  interpolateVector3Into,
} from './physics.js';

export class PlayerController {
  constructor(camera, world) {
    this.camera = camera;
    this.world = world;
    this.position = new THREE.Vector3(0, 30, 0); // Feet-centred X/Z, feet-level Y; one unit = one block.
    this.previousPosition = this.position.clone();
    this.renderPosition = this.position.clone();
    this.velocity = new THREE.Vector3(); // Blocks per simulation tick, not blocks per render frame.
    this.yaw = 0;
    this.pitch = 0;
    this.grounded = false;
    this.jumpHeld = false;
    this.health = 100;
    this.food = 100;
    this.sprint = false;
    this.keys = new Set();
    this.move = { x: 0, z: 0 };
    this.pointerLocked = false;
    this.lastSafe = this.position.clone();
    this.tickAccumulator = 0;
    this.jumpRequested = false;
    this.lookDirection = new THREE.Vector3();

    addEventListener('keydown', event => {
      this.keys.add(event.code);
      if (['Space', 'ArrowUp', 'ArrowDown'].includes(event.code)) event.preventDefault();
    });
    addEventListener('keyup', event => this.keys.delete(event.code));
    document.addEventListener('mousemove', event => {
      if (!this.pointerLocked) return;
      this.yaw -= event.movementX * 0.0022;
      this.pitch = Math.max(-1.52, Math.min(1.52, this.pitch - event.movementY * 0.0022));
    });
    document.addEventListener('pointerlockchange', () => {
      this.pointerLocked = document.pointerLockElement === document.body;
    });
    document.addEventListener('click', event => {
      if (event.target instanceof Element && event.target.closest('#game canvas') && !this.isTouch() && !this.uiBlocked()) {
        document.body.requestPointerLock?.();
      }
    });
  }

  isTouch() { return matchMedia('(pointer:coarse)').matches; }
  uiBlocked() { return !!document.querySelector('#inventory-panel:not(.hidden),#pause-panel:not(.hidden)'); }
  setTouch(x, z) { this.move.x = x; this.move.z = z; }

  resetRenderInterpolation() {
    this.previousPosition.copy(this.position);
    this.renderPosition.copy(this.position);
  }

  jump() {
    if (!this.grounded) return false;
    this.jumpRequested = true;
    return true;
  }

  applyJumpImpulse() {
    if (!this.grounded) return false;
    this.velocity.y = PLAYER_PHYSICS.JUMP_IMPULSE;
    this.grounded = false;
    return true;
  }

  /** Axis-aligned player AABB collision. position.y is the feet plane. */
  collidesAt(x, y, z) {
    const radius = PLAYER_PHYSICS.WIDTH / 2;
    const epsilon = 1e-7;
    const aabb = {
      minX: x - radius, maxX: x + radius,
      minY: y, maxY: y + PLAYER_PHYSICS.HEIGHT,
      minZ: z - radius, maxZ: z + radius,
    };
    const minX = Math.floor(aabb.minX + epsilon);
    const maxX = Math.floor(aabb.maxX - epsilon);
    const minY = Math.floor(aabb.minY + epsilon);
    const maxY = Math.floor(aabb.maxY - epsilon);
    const minZ = Math.floor(aabb.minZ + epsilon);
    const maxZ = Math.floor(aabb.maxZ - epsilon);

    for (let by = minY; by <= maxY; by++) {
      for (let bx = minX; bx <= maxX; bx++) {
        for (let bz = minZ; bz <= maxZ; bz++) {
          const blockId = this.world.getBlock(bx, by, bz);
          if (intersectsBlockCollision(aabb, blockId, bx, by, bz, epsilon)) return true;
        }
      }
    }
    return false;
  }

  /**
   * Attempt Java-style automatic stepping against actual block collision tops.
   * A symmetric 3x3 set of nine foot samples covers the moved AABB; final AABB tests reject low ceilings.
   */
  tryStepUp(targetX, targetZ) {
    if (!this.grounded || typeof this.world.getCollisionSurface !== 'function') return null;
    const samples = getStepFootSamples(targetX, targetZ);
    const ceiling = this.position.y + PLAYER_PHYSICS.STEP_HEIGHT;
    const supports = samples.map(([x, z]) => this.world.getCollisionSurface(x, z, ceiling));
    const stepY = chooseStepUpSurface(this.position.y, supports);
    if (stepY === null) return null;
    // Check both the vertical raise at the current column and the translated
    // final AABB; a roof/overhang must block a step rather than be clipped.
    if (this.collidesAt(this.position.x, stepY, this.position.z)
      || this.collidesAt(targetX, stepY, targetZ)) return null;
    return stepY;
  }

  /** Move an axis in bounded substeps to prevent tunnelling through voxel walls. */
  moveAxis(axis, amount) {
    if (Math.abs(amount) < 1e-10) return false;
    const steps = Math.max(1, Math.ceil(Math.abs(amount) / PLAYER_PHYSICS.MAX_SUBSTEP));
    const delta = amount / steps;
    for (let i = 0; i < steps; i++) {
      const x = this.position.x + (axis === 'x' ? delta : 0);
      const y = this.position.y + (axis === 'y' ? delta : 0);
      const z = this.position.z + (axis === 'z' ? delta : 0);
      if (this.collidesAt(x, y, z)) {
        if (axis !== 'y') {
          const stepY = this.tryStepUp(x, z);
          if (stepY !== null) { this.position.set(x, stepY, z); continue; }
        }
        return true;
      }
      this.position.set(x, y, z);
    }
    return false;
  }

  readInput() {
    const forward = (this.keys.has('KeyW') || this.keys.has('ArrowUp') ? 1 : 0)
      - (this.keys.has('KeyS') || this.keys.has('ArrowDown') ? 1 : 0) + this.move.z;
    const strafe = (this.keys.has('KeyD') || this.keys.has('ArrowRight') ? 1 : 0)
      - (this.keys.has('KeyA') || this.keys.has('ArrowLeft') ? 1 : 0) + this.move.x;
    const length = Math.hypot(forward, strafe);
    const sprinting = (this.keys.has('ShiftLeft') || this.keys.has('ShiftRight'))
      && length > 0.001 && this.food > 6;
    return { forward, strafe, sprinting };
  }

  /** One deterministic 20 Hz simulation tick. */
  simulateTick() {
    const input = this.readInput();
    const acceleration = horizontalAcceleration(input.strafe, input.forward, this.yaw, input.sprinting, this.grounded);
    const next = integrateHorizontal(this.velocity.x, this.velocity.z, acceleration.x, acceleration.z, this.grounded);

    // Position is integrated using the pre-drag velocity, matching the tick ordering.
    const hitX = this.moveAxis('x', next.moveVx);
    if (hitX) this.velocity.x = 0;
    else this.velocity.x = next.vx;
    const hitZ = this.moveAxis('z', next.moveVz);
    if (hitZ) this.velocity.z = 0;
    else this.velocity.z = next.vz;

    const jumpDown = this.keys.has('Space');
    if ((jumpDown && !this.jumpHeld) || this.jumpRequested) this.applyJumpImpulse();
    this.jumpRequested = false;
    this.jumpHeld = jumpDown;

    const verticalMove = this.grounded && this.velocity.y < 0 ? 0 : this.velocity.y;
    const hitY = this.moveAxis('y', verticalMove);
    this.grounded = hitY && verticalMove < 0;
    this.velocity.y = hitY ? 0 : integrateVertical(verticalMove, this.grounded);

    // A tiny downward probe stabilises ground contact on exact voxel boundaries.
    if (!this.grounded && this.velocity.y <= 0 && this.collidesAt(this.position.x, this.position.y - 0.025, this.position.z)) {
      this.grounded = true;
      this.velocity.y = 0;
    }
    if (this.position.y < 2) {
      this.position.copy(this.lastSafe);
      this.velocity.set(0, 0, 0);
      this.health = Math.max(1, this.health - 10);
    }
    if (this.grounded) this.lastSafe.copy(this.position);
  }

  /** Advance exactly one authoritative simulation tick. */
  advanceFixedTick() {
    this.previousPosition.copy(this.position);
    this.simulateTick();
  }

  /** Derive the render camera from authoritative position plus interpolation. */
  render(alpha = 1) {
    interpolateVector3Into(this.renderPosition, this.previousPosition, this.position, alpha);
    this.camera.position.set(this.renderPosition.x, this.renderPosition.y + PLAYER_PHYSICS.EYE_HEIGHT, this.renderPosition.z);
    this.camera.rotation.order = 'YXZ';
    this.camera.rotation.y = this.yaw;
    this.camera.rotation.x = this.pitch;
  }

  /** Standalone compatibility wrapper; the game composition root uses one shared clock. */
  update(dt) {
    this.tickAccumulator = Math.min(this.tickAccumulator + Math.min(Math.max(0, dt), 0.25), 0.25);
    while (this.tickAccumulator + 1e-10 >= PLAYER_PHYSICS.TICK_SECONDS) {
      this.advanceFixedTick();
      this.tickAccumulator -= PLAYER_PHYSICS.TICK_SECONDS;
      if (this.tickAccumulator < 0 && this.tickAccumulator > -1e-10) this.tickAccumulator = 0;
    }
    this.render(this.tickAccumulator / PLAYER_PHYSICS.TICK_SECONDS);
  }

  target() {
    this.camera.updateMatrixWorld();
    this.camera.getWorldDirection(this.lookDirection);
    return this.world.pickBlock({
      origin: this.camera.position,
      direction: this.lookDirection,
      maxDistance: CONFIG.BLOCK_REACH,
    });
  }
}