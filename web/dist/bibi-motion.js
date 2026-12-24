'use strict';

(() => {
  const root = document.documentElement;
  const canvas = document.querySelector('#landingField');
  const button = document.querySelector('#motionButton');
  const context = canvas.getContext('2d');
  const reducedMotion = matchMedia('(prefers-reduced-motion: reduce)');
  let paused = false;
  let visible = false;
  let frame = 0;
  let lastFrame = 0;
  let elapsed = 0;
  let width = 0;
  let height = 0;
  let pixelRatio = 1;

  // One fixed field so resize and pause never change particle positions at random.
  const particles = Array.from({ length: 480 }, (_, index) => {
    const sample = offset => {
      const value = Math.sin((index + 1) * 127.1 + offset * 311.7) * 43758.5453;
      return value - Math.floor(value);
    };
    return {
      x: (sample(1) - .5) * 2.45,
      z: sample(2),
      lift: sample(3),
      size: .45 + sample(4) * .85,
      color: index % 13 === 0 ? '241,169,196' : index % 4 === 0 ? '188,239,250' : '112,229,210',
      glint: index % 9 === 0,
    };
  });

  function resize() {
    if (!context) return;
    width = canvas.clientWidth;
    height = canvas.clientHeight;
    if (!width || !height) return;
    pixelRatio = Math.min(devicePixelRatio || 1, 1.5);
    canvas.width = Math.round(width * pixelRatio);
    canvas.height = Math.round(height * pixelRatio);
    context.setTransform(pixelRatio, 0, 0, pixelRatio, 0, 0);
    schedule();
  }

  function draw(time) {
    frame = 0;
    if (!visible || !width || !height) return;
    const animate = !paused && !reducedMotion.matches;
    if (animate && lastFrame && time - lastFrame < 32) {
      schedule();
      return;
    }
    if (animate && lastFrame) elapsed += Math.min(time - lastFrame, 50);
    lastFrame = animate ? time : 0;
    const seconds = elapsed / 1000;
    const mobile = width < 760;
    const horizon = height * (mobile ? .19 : .37);
    const origin = width * (mobile ? .51 : .60);
    const unit = Math.min(width, 1240);
    context.clearRect(0, 0, width, height);

    const count = mobile ? 192 : particles.length;
    for (let index = 0; index < count; index++) {
      const particle = particles[index];
      const depth = (particle.z + seconds * (.025 + .012 * particle.lift)) % 1;
      const perspective = .22 + depth * depth * .78;
      const fade = Math.min(1, depth * 12, (1 - depth) * 14);
      const x = origin + (particle.x + Math.sin(seconds * .36 + depth * 5) * .055) * unit * perspective;
      const y = horizon + height * (.05 + .68 * depth * depth) - particle.lift * height * .21 * perspective;
      const radius = particle.size * (1 + depth * 3);
      if (x + radius < 0 || x - radius > width || y - radius > height) continue;
      const glint = .76 + Math.sin(seconds * 1.4 + particle.lift * 15) * .24;
      const alpha = fade * glint * (.25 + depth * .39);
      context.fillStyle = `rgba(${particle.color},${alpha.toFixed(3)})`;
      context.beginPath();
      if (particle.glint) {
        context.moveTo(x, y - radius * 2.3);
        context.lineTo(x + radius * .4, y - radius * .35);
        context.lineTo(x + radius * 1.4, y);
        context.lineTo(x + radius * .4, y + radius * .35);
        context.lineTo(x, y + radius * 2.3);
        context.lineTo(x - radius * .4, y + radius * .35);
        context.lineTo(x - radius * 1.4, y);
        context.lineTo(x - radius * .4, y - radius * .35);
      } else {
        context.ellipse(x, y, radius, radius * (.39 + particle.lift * .29), -.25, 0, Math.PI * 2);
      }
      context.fill();
    }
    if (animate) schedule();
  }

  function schedule() {
    if (context && !frame && visible) frame = requestAnimationFrame(draw);
  }

  function syncMotion() {
    const stopped = paused || reducedMotion.matches;
    root.dataset.motionPaused = String(stopped);
    button.hidden = reducedMotion.matches;
    button.setAttribute('aria-pressed', String(paused));
    lastFrame = 0;
    schedule();
    document.dispatchEvent(new Event('bibi-motion-change'));
  }

  button.addEventListener('click', () => {
    paused = !paused;
    syncMotion();
  });
  reducedMotion.addEventListener('change', syncMotion);
  syncMotion();

  new ResizeObserver(resize).observe(canvas);
  new IntersectionObserver(([entry]) => {
    visible = entry.isIntersecting;
    lastFrame = 0;
    schedule();
  }).observe(canvas);

  const sections = new IntersectionObserver(entries => {
    for (const entry of entries) {
      if (!entry.isIntersecting) continue;
      entry.target.classList.add('arrived');
      sections.unobserve(entry.target);
    }
  }, { threshold: .12 });
  document.querySelectorAll('.landing-section').forEach(section => sections.observe(section));
})();
