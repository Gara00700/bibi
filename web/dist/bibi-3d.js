'use strict';

(() => {
  const canvas = document.querySelector('#bibiModel');
  const stage = canvas.parentElement;
  const hint = stage.nextElementSibling.querySelector('.product-hint');
  const motion = matchMedia('(prefers-reduced-motion: reduce)');
  let visible = false;
  let scene;
  let failed = false;

  function useStill() {
    failed = true;
    scene = undefined;
    canvas.removeAttribute('tabindex');
    stage.classList.remove('ready');
    hint.hidden = true;
  }

  canvas.addEventListener('webglcontextlost', useStill);
  new IntersectionObserver(([entry]) => {
    visible = entry.isIntersecting;
    if (!visible || failed) return;
    if (scene) scene.resume();
    else {
      scene = { resume() {} };
      createScene().then(controller => {
        if (failed) return;
        scene = controller;
        stage.classList.add('ready');
        hint.hidden = false;
        canvas.tabIndex = 0;
        scene.resume();
      }).catch(useStill);
    }
  }).observe(stage);

  async function createScene() {
    const gl = canvas.getContext('webgl', { alpha: true, antialias: true });
    if (!gl) throw new Error('WebGL unavailable');

    const program = gl.createProgram();
    function attach(type, source) {
      const shader = gl.createShader(type);
      gl.shaderSource(shader, source);
      gl.compileShader(shader);
      if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(shader));
      gl.attachShader(program, shader);
      gl.deleteShader(shader);
    }

    attach(gl.VERTEX_SHADER, `
      attribute vec3 position;
      attribute vec3 normal;
      uniform vec2 angle;
      uniform float aspect;
      uniform float lift;
      varying vec3 surfaceNormal;
      varying vec2 uv;
      vec3 rotate(vec3 point) {
        float a = cos(angle.x), b = sin(angle.x);
        float c = cos(angle.y), d = sin(angle.y);
        vec3 pitch = vec3(point.x, a * point.y - b * point.z, b * point.y + a * point.z);
        return vec3(c * pitch.x + d * pitch.z, pitch.y, -d * pitch.x + c * pitch.z);
      }
      void main() {
        vec3 point = rotate(position - vec3(0., 2.8, 11.8));
        surfaceNormal = rotate(normal);
        uv = vec2(.5 + position.x / 34.8, .5 - position.y / 34.8);
        float perspective = 1. + point.z / 260.;
        gl_Position = vec4(point.x / (aspect * 36.), (point.y + lift) / 36., point.z / 80., perspective);
      }`);
    attach(gl.FRAGMENT_SHADER, `
      precision mediump float;
      uniform vec3 color;
      uniform bool screen;
      uniform sampler2D picture;
      varying vec3 surfaceNormal;
      varying vec2 uv;
      void main() {
        vec3 n = normalize(surfaceNormal);
        float key = max(0., dot(n, normalize(vec3(-.6,.8,-1.))));
        float edge = max(0., dot(n, normalize(vec3(1.,-.3,.5))));
        float rim = pow(1. - abs(n.z), 2.);
        float faceGlow = (1. - smoothstep(.1, 1.1, distance(uv, vec2(.23, .18)))) * .12;
        float grain = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898,78.233))) * 43758.5453) * .026;
        vec3 plastic = color * (.49 + key * .59 + faceGlow - grain)
          + vec3(.23,.12,.22) * (edge + rim * .4);
        if (screen) {
          float border = smoothstep(.405, .49, length(uv - .5));
          float gloss = smoothstep(.12, .95, uv.x - uv.y + .45) * .17;
          plastic = mix(texture2D(picture, uv).rgb, vec3(.045,.018,.07), border) + vec3(.36,.22,.52) * gloss;
        }
        gl_FragColor = vec4(plastic, 1.);
      }`);
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
    gl.useProgram(program);

    const image = new Image();
    image.src = 'heroes-home.webp';
    const [mesh] = await Promise.all([
      fetch('bibi-model.bin').then(response => {
        if (!response.ok) throw new Error('Model unavailable');
        return response.arrayBuffer();
      }),
      image.decode(),
    ]);
    const materials = [
      { color: [.95, .65, .76] },
      { color: [.88, .53, .68] },
      { color: [.43, .22, .37] },
      { color: [.51, .28, .68] },
      { color: [.10, .055, .15] },
    ];
    const header = new DataView(mesh);
    let offset = 0;
    for (const [index, material] of materials.entries()) {
      material.start = offset;
      material.count = header.getUint32(index * 4, true);
      offset += material.count;
    }
    const packed = new Int16Array(mesh, materials.length * 4);
    if (packed.length !== offset * 6 || materials.some(({ count }) => count % 3 || !count)) {
      throw new Error('Invalid model');
    }
    const caseVertices = Float32Array.from(packed, (value, index) => value / (index % 6 < 3 ? 100 : 32767));
    const screenVertices = [];
    function glassVertex(angle, radius) {
      screenVertices.push(Math.cos(angle) * radius, Math.sin(angle) * radius, 0.6, 0, 0, -1);
    }
    for (let side = 0; side < 96; side++) {
      glassVertex(0, 0);
      glassVertex(side * Math.PI / 48, 17.42);
      glassVertex((side + 1) * Math.PI / 48, 17.42);
    }
    const vertices = new Float32Array(caseVertices.length + screenVertices.length);
    vertices.set(caseVertices);
    vertices.set(screenVertices, caseVertices.length);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, vertices, gl.STATIC_DRAW);
    for (const [name, offset] of [['position', 0], ['normal', 12]]) {
      const attribute = gl.getAttribLocation(program, name);
      gl.enableVertexAttribArray(attribute);
      gl.vertexAttribPointer(attribute, 3, gl.FLOAT, false, 24, offset);
    }
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, image);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    gl.enable(gl.DEPTH_TEST);

    const angle = gl.getUniformLocation(program, 'angle');
    const aspect = gl.getUniformLocation(program, 'aspect');
    const lift = gl.getUniformLocation(program, 'lift');
    const color = gl.getUniformLocation(program, 'color');
    const screen = gl.getUniformLocation(program, 'screen');
    const shellCount = caseVertices.length / 6;
    let yaw = 0.48;
    let pitch = -0.15;
    let frame = 0;
    let interactive = false;
    let pointer;
    let previousFrame = 0;
    let elapsed = 0;
    let orbitYaw = 0;
    let orbitPitch = 0;
    let orbitLift = 0;

    function draw(time) {
      frame = 0;
      if (!visible || failed) return;
      const scale = Math.min(devicePixelRatio || 1, 1.7);
      const width = Math.min(1100, Math.round(canvas.clientWidth * scale));
      const height = Math.min(1100, Math.round(canvas.clientHeight * scale));
      if (!width || !height) return;
      if (canvas.width !== width || canvas.height !== height) {
        canvas.width = width;
        canvas.height = height;
        gl.viewport(0, 0, width, height);
      }
      const paused = document.documentElement.dataset.motionPaused === 'true';
      const animate = !paused && !motion.matches && !interactive;
      if (animate && previousFrame) {
        elapsed += Math.min(time - previousFrame, 34) / 1000;
        orbitYaw = Math.sin(elapsed * .82) * .21;
        orbitPitch = Math.sin(elapsed * .56) * .10;
        orbitLift = Math.sin(elapsed * 1.18) * 1.65;
      }
      previousFrame = animate ? time : 0;
      gl.uniform2f(angle, pitch + orbitPitch, yaw + orbitYaw);
      gl.uniform1f(aspect, width / height);
      gl.uniform1f(lift, orbitLift);
      gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
      gl.uniform1i(screen, 0);
      for (const material of materials) {
        gl.uniform3fv(color, material.color);
        gl.drawArrays(gl.TRIANGLES, material.start, material.count);
      }
      gl.uniform1i(screen, 1);
      gl.drawArrays(gl.TRIANGLES, shellCount, screenVertices.length / 6);
      if (animate) resume();
    }

    function resume() {
      if (!frame && visible && !failed) frame = requestAnimationFrame(draw);
    }
    function rotate(dx, dy) {
      interactive = true;
      yaw += dx + orbitYaw;
      pitch = Math.max(-1.35, Math.min(1.35, pitch + dy + orbitPitch));
      orbitYaw = orbitPitch = orbitLift = 0;
      resume();
    }

    canvas.addEventListener('pointerdown', event => {
      if (!event.isPrimary || event.button !== 0) return;
      pointer = [event.pointerId, event.clientX, event.clientY];
      canvas.setPointerCapture(event.pointerId);
    });
    canvas.addEventListener('pointermove', event => {
      if (!pointer || event.pointerId !== pointer[0]) return;
      rotate((event.clientX - pointer[1]) * 0.012, (event.clientY - pointer[2]) * 0.012);
      pointer = [event.pointerId, event.clientX, event.clientY];
    });
    canvas.addEventListener('lostpointercapture', () => { pointer = undefined; });
    canvas.addEventListener('keydown', event => {
      const directions = { ArrowLeft: [-.17, 0], ArrowRight: [.17, 0], ArrowUp: [0, -.17], ArrowDown: [0, .17] };
      if (!directions[event.key]) return;
      event.preventDefault();
      rotate(...directions[event.key]);
    });
    document.addEventListener('bibi-motion-change', () => {
      previousFrame = 0;
      if (motion.matches) orbitYaw = orbitPitch = orbitLift = 0;
      resume();
    });
    new ResizeObserver(resume).observe(stage);
    return { resume };
  }
})();
