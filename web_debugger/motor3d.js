import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { RoomEnvironment } from 'three/addons/environments/RoomEnvironment.js';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import { STLLoader } from 'three/addons/loaders/STLLoader.js';

/**
 * High-precision procedural NEMA 23 (57x57x76mm) stepper motor 3D viewport.
 * Scale: 1 scene unit = 10 mm. Motor axis aligns with +Z (shaft pointing forward).
 */
export class Motor3DView {
  constructor(container) {
    this.container = container;
    this.scene = new THREE.Scene();

    const w = container.clientWidth || 800;
    const h = container.clientHeight || 600;

    this.camera = new THREE.PerspectiveCamera(38, w / h, 0.1, 120);
    this.camera.position.set(8.6, 5.8, 10.6);

    this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    this.renderer.setSize(w, h);
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = 1.18;
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFSoftShadowMap;
    container.appendChild(this.renderer.domElement);

    // Studio metallic reflections without external HDR files
    const pmrem = new THREE.PMREMGenerator(this.renderer);
    this.scene.environment = pmrem.fromScene(new RoomEnvironment(), 0.04).texture;
    pmrem.dispose();

    this.controls = new OrbitControls(this.camera, this.renderer.domElement);
    this.controls.enableDamping = true;
    this.controls.dampingFactor = 0.06;
    this.controls.minDistance = 5;
    this.controls.maxDistance = 28;
    this.controls.target.set(0, 0.2, 0.4);

    // State driven by telemetry
    this.state = {
      posDeg: 0,
      targetDeg: 0,
      velRpm: 0,
      enabled: false,
      stealth: true,
      fault: false,
      overtempPrewarn: false,
      currentRatio: 0,
    };
    this.displayDeg = 0;
    this.camLerp = null;
    this.targetScale = new THREE.Vector3(1, 1, 1);

    this._setupLights();
    this._setupStudioFloor();
    this.motorRoot = new THREE.Group();
    this.scene.add(this.motorRoot);

    this._buildNema23();
    this._buildHudRings();

    this._onResize = this._handleResize.bind(this);
    window.addEventListener('resize', this._onResize);

    this.clock = new THREE.Clock();
    this._animate();
  }

  _setupLights() {
    const key = new THREE.DirectionalLight(0xf0f9ff, 2.2);
    key.position.set(10, 14, 12);
    key.castShadow = true;
    key.shadow.mapSize.set(1024, 1024);
    key.shadow.camera.near = 2;
    key.shadow.camera.far = 36;
    key.shadow.camera.left = -8;
    key.shadow.camera.right = 8;
    key.shadow.camera.top = 8;
    key.shadow.camera.bottom = -8;
    key.shadow.bias = -0.0005;
    this.scene.add(key);

    const rim = new THREE.DirectionalLight(0x38bdf8, 1.15);
    rim.position.set(-10, 5, -9);
    this.scene.add(rim);

    const fill = new THREE.PointLight(0x818cf8, 0.7, 25);
    fill.position.set(0, -5, 8);
    this.scene.add(fill);

    this.statusLight = new THREE.PointLight(0x38bdf8, 0.8, 14);
    this.statusLight.position.set(0, 1.5, 4.8);
    this.scene.add(this.statusLight);
  }

  _setupStudioFloor() {
    const grid = new THREE.GridHelper(28, 28, 0x1e3a5f, 0x111d33);
    grid.position.y = -3.15;
    grid.material.opacity = 0.55;
    grid.material.transparent = true;
    this.scene.add(grid);

    const floor = new THREE.Mesh(
      new THREE.CircleGeometry(14, 64),
      new THREE.ShadowMaterial({ opacity: 0.38 })
    );
    floor.rotation.x = -Math.PI / 2;
    floor.position.y = -3.14;
    floor.receiveShadow = true;
    this.scene.add(floor);
  }

  _createRoundedSquareShape(size, radius) {
    const s = size / 2;
    const r = radius;
    const shape = new THREE.Shape();
    shape.moveTo(-s + r, -s);
    shape.lineTo(s - r, -s);
    shape.quadraticCurveTo(s, -s, s, -s + r);
    shape.lineTo(s, s - r);
    shape.quadraticCurveTo(s, s, s - r, s);
    shape.lineTo(-s + r, s);
    shape.quadraticCurveTo(-s, s, -s, s - r);
    shape.lineTo(-s, -s + r);
    shape.quadraticCurveTo(-s, -s, -s + r, -s);
    return shape;
  }

  _buildNema23() {
    this.nemaGroup = new THREE.Group();
    this.motorRoot.add(this.nemaGroup);

    // Materials
    const aluMat = new THREE.MeshStandardMaterial({
      color: 0xd0d8e4,
      metalness: 0.84,
      roughness: 0.28,
    });
    const darkAluMat = new THREE.MeshStandardMaterial({
      color: 0x1c2230,
      metalness: 0.72,
      roughness: 0.42,
    });
    const statorMat = new THREE.MeshStandardMaterial({
      color: 0x121620,
      metalness: 0.55,
      roughness: 0.52,
    });
    const shaftMat = new THREE.MeshStandardMaterial({
      color: 0xe6edf5,
      metalness: 0.96,
      roughness: 0.14,
    });
    const boltMat = new THREE.MeshStandardMaterial({
      color: 0x94a3b8,
      metalness: 0.9,
      roughness: 0.25,
    });
    const brassMat = new THREE.MeshStandardMaterial({
      color: 0x38bdf8,
      metalness: 0.7,
      roughness: 0.22,
      emissive: 0x075985,
      emissiveIntensity: 0.45,
    });

    // 1. Front Mounting Flange (57.2 x 57.2 x 11.5 mm)
    const flangeShape = this._createRoundedSquareShape(5.72, 0.45);
    const holePitch = 2.357; // 47.14 / 2 mm
    for (const sx of [-1, 1]) {
      for (const sy of [-1, 1]) {
        const hole = new THREE.Path();
        hole.absarc(sx * holePitch, sy * holePitch, 0.26, 0, Math.PI * 2, false);
        flangeShape.holes.push(hole);
      }
    }
    const frontFlangeGeo = new THREE.ExtrudeGeometry(flangeShape, {
      depth: 0.95,
      bevelEnabled: true,
      bevelSegments: 3,
      steps: 1,
      bevelSize: 0.08,
      bevelThickness: 0.08,
    });
    const frontFlange = new THREE.Mesh(frontFlangeGeo, aluMat);
    frontFlange.position.z = 2.55;
    frontFlange.castShadow = true;
    frontFlange.receiveShadow = true;
    this.nemaGroup.add(frontFlange);

    // 2. Central Pilot Boss (Ø38.1mm x 1.8mm) + Bearing Seal
    const boss = new THREE.Mesh(
      new THREE.CylinderGeometry(1.905, 1.94, 0.22, 48),
      aluMat
    );
    boss.rotation.x = Math.PI / 2;
    boss.position.z = 3.68;
    boss.castShadow = true;
    this.nemaGroup.add(boss);

    const seal = new THREE.Mesh(
      new THREE.CylinderGeometry(0.85, 0.85, 0.25, 32),
      darkAluMat
    );
    seal.rotation.x = Math.PI / 2;
    seal.position.z = 3.70;
    this.nemaGroup.add(seal);

    // 3. Laminated Black Silicon-Steel Stator Stack (56.4 x 56.4 x 52mm)
    const statorShape = this._createRoundedSquareShape(5.60, 0.55);
    const statorCore = new THREE.Mesh(
      new THREE.ExtrudeGeometry(statorShape, {
        depth: 5.1,
        bevelEnabled: true,
        bevelSegments: 2,
        bevelSize: 0.06,
        bevelThickness: 0.06,
      }),
      statorMat
    );
    statorCore.position.z = -2.58;
    statorCore.castShadow = true;
    statorCore.receiveShadow = true;
    this.nemaGroup.add(statorCore);

    // Subtle lamination ribs along the stator body
    const ribGeo = new THREE.BoxGeometry(5.68, 5.68, 0.055);
    for (let i = 0; i < 14; i++) {
      const rib = new THREE.Mesh(ribGeo, darkAluMat);
      rib.position.z = -2.25 + i * 0.34;
      this.nemaGroup.add(rib);
    }

    // 4. Rear Anodized Aluminum Endcap (57.2 x 57.2 x 11mm)
    const rearShape = this._createRoundedSquareShape(5.72, 0.45);
    const rearCap = new THREE.Mesh(
      new THREE.ExtrudeGeometry(rearShape, {
        depth: 1.0,
        bevelEnabled: true,
        bevelSegments: 3,
        bevelSize: 0.08,
        bevelThickness: 0.08,
      }),
      aluMat
    );
    rearCap.position.z = -3.68;
    rearCap.castShadow = true;
    this.nemaGroup.add(rearCap);

    // 4 Stainless M4 Corner Through-Bolts
    const boltGeo = new THREE.CylinderGeometry(0.16, 0.16, 7.5, 12);
    boltGeo.rotateX(Math.PI / 2);
    const headGeo = new THREE.CylinderGeometry(0.28, 0.28, 0.22, 6);
    headGeo.rotateX(Math.PI / 2);
    for (const sx of [-1, 1]) {
      for (const sy of [-1, 1]) {
        const bolt = new THREE.Mesh(boltGeo, boltMat);
        bolt.position.set(sx * 2.52, sy * 2.52, -0.05);
        this.nemaGroup.add(bolt);

        const head = new THREE.Mesh(headGeo, boltMat);
        head.position.set(sx * 2.52, sy * 2.52, -3.76);
        this.nemaGroup.add(head);
      }
    }

    // 5. Rear 4-Pin Connector + Phase Wires (A+/A-/B+/B-)
    const jst = new THREE.Mesh(new THREE.BoxGeometry(1.4, 0.65, 0.75), darkAluMat);
    jst.position.set(0, -2.95, -3.15);
    this.nemaGroup.add(jst);

    const wireColors = [0xef4444, 0x3b82f6, 0x22c55e, 0x1f2937];
    wireColors.forEach((col, idx) => {
      const x = -0.36 + idx * 0.24;
      const curve = new THREE.CatmullRomCurve3([
        new THREE.Vector3(x, -3.05, -3.15),
        new THREE.Vector3(x * 1.1, -3.55, -3.6),
        new THREE.Vector3(x * 1.3, -3.45, -4.7),
      ]);
      const wire = new THREE.Mesh(
        new THREE.TubeGeometry(curve, 16, 0.065, 8, false),
        new THREE.MeshStandardMaterial({ color: col, roughness: 0.55 })
      );
      this.nemaGroup.add(wire);
    });

    // 6. Independently Rotating Shaft + Coupling Indicator Assembly
    this.rotorGroup = new THREE.Group();
    this.rotorGroup.position.z = 3.72;
    this.nemaGroup.add(this.rotorGroup);

    // Ø8mm Stainless D-cut shaft (length 24mm)
    const shaft = new THREE.Mesh(
      new THREE.CylinderGeometry(0.40, 0.40, 2.4, 32),
      shaftMat
    );
    shaft.rotation.x = Math.PI / 2;
    shaft.position.z = 1.2;
    shaft.castShadow = true;
    this.rotorGroup.add(shaft);

    // Machined D-cut flat dark highlight on shaft
    const dFlat = new THREE.Mesh(
      new THREE.BoxGeometry(0.62, 0.08, 1.65),
      darkAluMat
    );
    dFlat.position.set(0, 0.37, 1.55);
    this.rotorGroup.add(dFlat);

    // Anodized Aluminum Indicator Disc / Coupling Collar
    const collar = new THREE.Mesh(
      new THREE.CylinderGeometry(1.18, 1.24, 0.42, 40),
      darkAluMat
    );
    collar.rotation.x = Math.PI / 2;
    collar.position.z = 1.45;
    collar.castShadow = true;
    this.rotorGroup.add(collar);

    // Glowing Rotor Angle Pointer Fin (aligns with 0° = +Y top)
    const pointer = new THREE.Mesh(
      new THREE.BoxGeometry(0.14, 1.32, 0.48),
      brassMat
    );
    pointer.position.set(0, 0.62, 1.48);
    this.rotorGroup.add(pointer);

    const tipDot = new THREE.Mesh(
      new THREE.SphereGeometry(0.14, 16, 16),
      new THREE.MeshBasicMaterial({ color: 0x38bdf8 })
    );
    tipDot.position.set(0, 1.24, 1.52);
    this.rotorGroup.add(tipDot);
    this.rotorTipDot = tipDot;
  }

  _buildHudRings() {
    // 360° Protractor Ring around front pilot boss
    const ringZ = 5.18;
    const ringRadius = 2.48;

    const ringGeo = new THREE.RingGeometry(ringRadius - 0.04, ringRadius, 96);
    const ringMat = new THREE.MeshBasicMaterial({
      color: 0x38bdf8,
      transparent: true,
      opacity: 0.35,
      side: THREE.DoubleSide,
    });
    const protractor = new THREE.Mesh(ringGeo, ringMat);
    protractor.position.z = ringZ;
    this.motorRoot.add(protractor);

    // 72 tick marks (major every 30 deg)
    const tickMatMajor = new THREE.MeshBasicMaterial({ color: 0x7dd3fc, transparent: true, opacity: 0.85 });
    const tickMatMinor = new THREE.MeshBasicMaterial({ color: 0x475569, transparent: true, opacity: 0.6 });
    for (let i = 0; i < 72; i++) {
      const ang = (i / 72) * Math.PI * 2;
      const isMajor = (i % 6 === 0);
      const len = isMajor ? 0.28 : 0.13;
      const tick = new THREE.Mesh(
        new THREE.BoxGeometry(isMajor ? 0.045 : 0.025, len, 0.02),
        isMajor ? tickMatMajor : tickMatMinor
      );
      const r = ringRadius + len / 2 + 0.04;
      tick.position.set(Math.sin(ang) * r, Math.cos(ang) * r, ringZ);
      tick.rotation.z = -ang;
      this.motorRoot.add(tick);
    }

    // Target Angle Ghost Marker (Amber Triangle)
    this.targetMarkerGroup = new THREE.Group();
    this.targetMarkerGroup.position.z = ringZ + 0.03;
    const cone = new THREE.Mesh(
      new THREE.ConeGeometry(0.16, 0.34, 3),
      new THREE.MeshBasicMaterial({ color: 0xfbbf24 })
    );
    cone.position.y = ringRadius + 0.42;
    cone.rotation.z = Math.PI;
    this.targetMarkerGroup.add(cone);
    this.motorRoot.add(this.targetMarkerGroup);

    // Status Aura Ring wrapping the stator mid-plane
    const auraGeo = new THREE.TorusGeometry(3.55, 0.055, 16, 96);
    this.auraMat = new THREE.MeshBasicMaterial({
      color: 0x38bdf8,
      transparent: true,
      opacity: 0.55,
    });
    this.auraRing = new THREE.Mesh(auraGeo, this.auraMat);
    this.auraRing.position.z = 0.0;
    this.motorRoot.add(this.auraRing);
  }

  updateTelemetry(t) {
    if (typeof t.pos_deg === 'number') this.state.posDeg = t.pos_deg;
    if (typeof t.target_deg === 'number') this.state.targetDeg = t.target_deg;
    if (typeof t.vel_rpm === 'number') this.state.velRpm = t.vel_rpm;
    this.state.enabled = Boolean(t.en);
    this.state.stealth = Boolean(t.stealth);
    this.state.fault = Boolean(t.fault);
    this.state.overtempPrewarn = Boolean(t.flags && t.flags.otpw);
    this.state.currentRatio = Math.min(1, (t.rms_ma || 0) / 3000);
  }

  setMotorSize(sizeMm) {
    // Visual 3D proportions for 28 (NEMA11), 35 (NEMA14), 42 (NEMA17), 57 (NEMA23), 86 (NEMA34)
    const table = {
      28: [0.56, 0.56, 0.62],
      35: [0.66, 0.66, 0.68],
      42: [0.76, 0.76, 0.76],
      57: [1.00, 1.00, 1.00],
      86: [1.26, 1.26, 1.18],
    };
    const s = table[Number(sizeMm)] || table[57];
    this.targetScale.set(s[0], s[1], s[2]);
  }

  setCameraPreset(preset) {
    const map = {
      iso: { pos: [8.6, 5.8, 10.6], target: [0, 0.2, 0.6] },
      front: { pos: [0, 0.5, 13.5], target: [0, 0.2, 1.5] },
      side: { pos: [13.5, 1.4, 0.5], target: [0, 0, 0.5] },
      rear: { pos: [-7.5, 4.5, -10.5], target: [0, -0.3, -0.5] },
    };
    const p = map[preset] || map.iso;
    this.camLerp = {
      pos: new THREE.Vector3(...p.pos),
      target: new THREE.Vector3(...p.target),
      alpha: 0,
    };
  }

  async loadCustomModel(file) {
    const ext = file.name.split('.').pop().toLowerCase();
    const url = URL.createObjectURL(file);
    try {
      let obj;
      if (ext === 'glb' || ext === 'gltf') {
        const loader = new GLTFLoader();
        const gltf = await loader.loadAsync(url);
        obj = gltf.scene;
      } else if (ext === 'stl') {
        const loader = new STLLoader();
        const geom = await loader.loadAsync(url);
        geom.computeVertexNormals();
        obj = new THREE.Mesh(
          geom,
          new THREE.MeshStandardMaterial({ color: 0xcbd5e1, metalness: 0.7, roughness: 0.3 })
        );
      } else {
        throw new Error('仅支持 .glb / .gltf / .stl 格式');
      }

      // Normalize imported model to ~6 units size
      const box = new THREE.Box3().setFromObject(obj);
      const size = new THREE.Vector3();
      const center = new THREE.Vector3();
      box.getSize(size);
      box.getCenter(center);
      const maxDim = Math.max(size.x, size.y, size.z) || 1;
      const scale = 7.5 / maxDim;
      obj.scale.setScalar(scale);
      obj.position.sub(center.multiplyScalar(scale));

      if (this.customModel) {
        this.motorRoot.remove(this.customModel);
      }
      this.nemaGroup.visible = false;
      this.customModel = obj;
      this.motorRoot.add(obj);
    } finally {
      URL.revokeObjectURL(url);
    }
  }

  _handleResize() {
    const w = this.container.clientWidth || 800;
    const h = this.container.clientHeight || 600;
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.renderer.setSize(w, h);
  }

  _animate() {
    requestAnimationFrame(() => this._animate());
    const dt = Math.min(this.clock.getDelta(), 0.05);
    const elapsed = this.clock.elapsedTime;

    // Smooth camera preset transitions
    if (this.camLerp) {
      this.camera.position.lerp(this.camLerp.pos, 0.12);
      this.controls.target.lerp(this.camLerp.target, 0.12);
      if (this.camera.position.distanceTo(this.camLerp.pos) < 0.05) {
        this.camLerp = null;
      }
    }

    // Smoothly morph motor frame proportions when switching between 28 / 35 / 42 / 57 / 86
    if (this.nemaGroup && this.nemaGroup.visible) {
      this.nemaGroup.scale.lerp(this.targetScale, Math.min(1, dt * 10));
    }

    // Smoothly interpolate shaft angle (and extrapolate slightly during high-speed velocity)
    const diff = this.state.posDeg - this.displayDeg;
    this.displayDeg += diff * Math.min(1, dt * 18);
    const rad = -(this.displayDeg * Math.PI) / 180;
    if (this.rotorGroup) {
      this.rotorGroup.rotation.z = rad;
    }
    if (this.targetMarkerGroup) {
      this.targetMarkerGroup.rotation.z = -(this.state.targetDeg * Math.PI) / 180;
    }

    // Dynamic status color & pulse
    let targetColor = 0x475569; // Disabled slate
    let opacity = 0.25;
    if (this.state.fault) {
      targetColor = 0xef4444;
      opacity = 0.45 + 0.45 * Math.abs(Math.sin(elapsed * 7));
    } else if (this.state.overtempPrewarn) {
      targetColor = 0xfbbf24;
      opacity = 0.65;
    } else if (this.state.enabled) {
      targetColor = this.state.stealth ? 0x34d399 : 0x38bdf8;
      const speedBoost = Math.min(0.35, Math.abs(this.state.velRpm) / 300);
      opacity = 0.45 + speedBoost;
    }

    this.auraMat.color.lerp(new THREE.Color(targetColor), 0.15);
    this.auraMat.opacity = opacity;
    this.statusLight.color.copy(this.auraMat.color);
    this.rotorTipDot.material.color.copy(this.auraMat.color);

    this.controls.update();
    this.renderer.render(this.scene, this.camera);
  }
}
