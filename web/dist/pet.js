// The keychain's pet, drawn in the browser the way pet.cpp draws it.
//
// pet-art.bin holds the grey pieces of every species (LZ4 blocks of four
// planes: coverage, tone, colour regions, mix); pet-art.json says where each
// one is. The genes, colours and names follow genes.cpp. When those change on
// the keychain, change them here too.
'use strict';

const BibiPet = (() => {
  // ------------------------------------------------------------- genes

  const COLORS = [
    ['Рыжий', 0xE8964E, 0], ['Кремовый', 0xF2D7AE, 0], ['Коричневый', 0x9A6440, 0], ['Белый', 0xF7F2EB, 0],
    ['Чёрный', 0x4A4044, 0], ['Серый', 0xA4A6B0, 0], ['Золотой', 0xF4BE58, 1], ['Шоколадный', 0x7A4C33, 1],
    ['Серебристый', 0xD0D4DE, 1], ['Персиковый', 0xFFB496, 1], ['Огненный', 0xE8743A, 1], ['Мятный', 0x9DE2C6, 2],
    ['Лавандовый', 0xC3A6EF, 2], ['Розовый', 0xF5A6C3, 2], ['Голубой', 0x9AC6F3, 2], ['Полночный', 0x3C4878, 3],
    ['Вишнёвый', 0xB8435C, 3], ['Солнечный', 0xFFD95A, 3], ['Радужный', 0xFF8A8A, 4], ['Звёздный', 0x2E3466, 4],
    ['Призрачный', 0xE6EEFF, 4],
  ];
  const RAINBOW = 18, STARRY = 19, GHOST = 20;
  const NATURAL = [[0, 1, 2, 3, 4, 5], [5, 0, 4, 3, 1, 2], [10, 10, 10, 10, 3, 8], [3, 5, 2, 1, 3, 5], [3, 3, 3, 3, 3, 3]];
  const SPECIES = ['Щенок', 'Котёнок', 'Лисёнок', 'Зайчик', 'Панда'];
  const SPECIES_KEYS = ['dog', 'cat', 'fox', 'bunny', 'panda'];
  const EARS = ['dog_pointy', 'dog_floppy', 'dog_fluffy', 'cat', 'fox', 'bunny', 'panda'];
  const TAILS = ['dog_curl', 'dog_fluffy', 'dog_short', 'cat', 'fox', 'bunny', 'panda'];
  const COATS = ['Гладкая', 'Пушистая', 'Кудрявая', 'Лохматая'];
  const PATTERNS = ['Однотонный', 'Пятнистый', 'В носочках', 'В маске', 'С чепраком', 'Полосатый', 'С сердечком'];
  const EYES = ['Карие', 'Голубые', 'Зелёные', 'Разные', 'Золотые'];
  const RARITY = ['Обычный', 'Необычный', 'Редкий', 'Эпический', 'Легендарный'];
  const STAGES = ['Малыш', 'Ребёнок', 'Подросток', 'Взрослый', 'Старичок'];
  const FORMS = ['Малыш', 'Ребёнок', 'Подросток', 'Хулиган', 'Золотце', 'Умница', 'Добряк', 'Шалун', 'Лохматик', 'Амурчик'];
  const SPECIES_SIZE = [1, 0.96, 0.96, 0.86, 1];
  const STAGE_SCALE = [580, 700, 800, 900, 900];
  const ADULT_SCALE = 900;
  const PATTERN = { solid: 0, spots: 1, socks: 2, mask: 3, saddle: 4, stripes: 5, heart: 6 };
  const FORM = { teen_rough: 3, golden: 4, shaggy: 8, cupid: 9 };

  const unpack = p => ({
    species: p & 7, ears: p >>> 3 & 7, tail: p >>> 6 & 7, coat: p >>> 9 & 3,
    base: p >>> 11 & 31, marking: p >>> 16 & 31, pattern: p >>> 21 & 7, eyes: p >>> 24 & 7, long: (p >>> 27 & 1) === 1,
  });

  function valid(p) {
    if (!Number.isInteger(p) || p < 0 || p >>> 28) return false;
    const g = unpack(p);
    return (!g.long || g.species === 0) && g.species < 5 && g.ears < 7 && g.tail < 7 && g.base < 21 && g.marking < 21 && g.pattern < 7 && g.eyes < 5;
  }

  const nativeEars = s => [0, 3, 4, 5, 6][s];
  const nativeTail = s => [0, 3, 4, 5, 6][s];
  const nativeParts = g => g.species === 0 ? g.ears <= 2 && g.tail <= 2
    : g.ears === nativeEars(g.species) && g.tail === nativeTail(g.species);
  const colorFor = (species, color) => NATURAL[species].includes(color) ? 0 : COLORS[color][2];
  const patternRarity = p => p === PATTERN.heart ? 3 : p === PATTERN.mask || p === PATTERN.saddle ? 1 : 0;
  const coatRarity = c => c >= 2 ? 1 : 0;

  function rarity(g) {
    let r = colorFor(g.species, g.base);
    const marked = g.pattern !== PATTERN.solid || g.species === 4 || g.species === 2;
    if (marked) r = Math.max(r, g.marking < RAINBOW ? colorFor(g.species, g.marking) : 3);
    r = Math.max(r, patternRarity(g.pattern), g.eyes, coatRarity(g.coat));
    if (!nativeParts(g)) r = Math.max(r, 2);
    return r;
  }

  function breed(g) {
    if (!nativeParts(g)) return 'Гибрид';
    if (g.species !== 0) return SPECIES[g.species];
    if (g.long) return 'Такса';
    if (g.coat === 2 && g.ears === 1) return 'Пудель';
    if (g.pattern === PATTERN.spots && g.base === 3 && g.ears === 1) return 'Далматинец';
    if (g.ears === 0) return g.tail === 0 ? 'Сиба-ину' : g.tail === 2 ? 'Корги' : g.pattern === PATTERN.mask ? 'Хаски' : 'Лайка';
    if (g.ears === 1) return g.tail === 2 ? 'Бигль' : g.tail === 0 ? 'Мопсик' : 'Спаниель';
    return g.tail === 2 ? 'Пушистик' : 'Шпиц';
  }

  function eyeRgb(eyes, side) {
    switch (eyes) {
      case 1: return 0x3C6FB8;
      case 2: return 0x3E8F5A;
      case 3: return side < 0 ? 0x3C6FB8 : 0xB8862E;
      case 4: return 0xD9A520;
      default: return 0x2A1C24;
    }
  }

  // What the passport on the keychain says about these genes.
  function describe(packed) {
    if (!valid(packed)) return null;
    const g = unpack(packed);
    const level = rarity(g);
    const markedSpecies = g.species === 4 || g.species === 2;
    return {
      species: SPECIES[g.species], breed: breed(g), color: COLORS[g.base][0], colorRgb: COLORS[g.base][1],
      marking: g.pattern !== PATTERN.solid || markedSpecies ? COLORS[g.marking][0] : null,
      pattern: PATTERNS[g.pattern], eyes: EYES[g.eyes], coat: COATS[g.coat], rarity: RARITY[level], rarityLevel: level,
    };
  }

  // ------------------------------------------------------------- pieces

  let pieces = null;
  const ready = (async () => {
    const [meta, blob] = await Promise.all([
      fetch('pet-art.json').then(r => r.json()),
      fetch('pet-art.bin').then(r => r.arrayBuffer()),
    ]);
    pieces = {};
    for (const [name, [w, h, x, y, pivotX, pivotY, front, raw, offset, size]] of Object.entries(meta))
      pieces[name] = { w, h, x, y, pivotX, pivotY, front: !!front, raw, packed: new Uint8Array(blob, offset, size) };
  })();

  // LZ4 block decoder, as unpack() in pet.cpp.
  function lz4(src, size) {
    const out = new Uint8Array(size);
    let i = 0, o = 0;
    while (i < src.length) {
      const token = src[i++];
      let literals = token >> 4;
      if (literals === 15) for (let b = 255; b === 255;) { b = src[i++]; literals += b; }
      out.set(src.subarray(i, i + literals), o);
      o += literals;
      i += literals;
      if (i >= src.length) break;
      const offset = src[i] | src[i + 1] << 8;
      i += 2;
      let length = token & 15;
      if (length === 15) for (let b = 255; b === 255;) { b = src[i++]; length += b; }
      length += 4;
      for (let m = o - offset; length--;) out[o++] = out[m++];
    }
    return out;
  }

  const planeCache = new Map();
  function planes(name) {
    let p = planeCache.get(name);
    if (!p) {
      const piece = pieces[name];
      p = lz4(piece.packed, piece.raw);
      planeCache.set(name, p);
    }
    return p;
  }

  // ------------------------------------------------------------- paint

  const rgb = c => [c >> 16 & 255, c >> 8 & 255, c & 255];

  function hsv(h, s, v) {
    h = (h % 360) / 60;
    const i = Math.floor(h), f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    const table = [[v, t, p], [q, v, p], [p, v, t], [p, q, v], [t, p, v], [v, p, q]];
    return table[i % 6].map(c => c * 255);
  }

  // Unsigned 32-bit arithmetic of hash3() in pet.cpp.
  function hash3(x, y, seed) {
    let h = (Math.imul(x, 0x8DA6B343) ^ Math.imul(y, 0xD8163841) ^ Math.imul(seed, 0xCB1AB31F)) >>> 0;
    h = (h ^ h >>> 13) >>> 0;
    h = Math.imul(h, 0x5BD1E995) >>> 0;
    return (h ^ h >>> 15) >>> 0;
  }

  function heartAt(x, y, cx, cy, size) {
    const u = (x - cx) / size, v = -(y - cy) / size + 0.25;
    const a = u * u + v * v - 1;
    return a * a * a - u * u * v * v * v <= 0;
  }

  const HEAD = 0, EAR_LEFT = 1, EAR_RIGHT = 2, BODY = 3, TAIL = 4;

  function marked(paint, piece, src, x, y) {
    const w = src.w, h = src.h;
    const head = piece === HEAD, body = piece === BODY, tail = piece === TAIL, ear = !head && !body && !tail;
    switch (paint.g.pattern) {
      case PATTERN.spots: {
        const cell = 22, cx = Math.trunc(x / cell), cy = Math.trunc(y / cell);
        const r = hash3(cx, cy, (paint.seed + piece * 7) >>> 0);
        if (r % 3 === 0) return false;
        const dx = x - (cx * cell + 5 + r % 12), dy = y - (cy * cell + 5 + (r >>> 5) % 12);
        const radius = 5 + (r >>> 10) % 5;
        return dx * dx + dy * dy < radius * radius;
      }
      case PATTERN.socks:
        if (body) return y > h * 0.78;
        if (tail) return Math.hypot(x - src.pivotX, y - src.pivotY) > 0.62 * Math.max(w, h);
        if (ear) return src.front ? y > h * 0.62 : y < h * 0.32;
        return false;
      case PATTERN.mask:
        if (head) return y < h * 0.36 && Math.abs(x - w * 0.5) > w * 0.05;
        if (body) return y < h * 0.3;
        return true;
      case PATTERN.saddle: {
        if (!body) return tail;
        const u = (x - w * 0.5) / (w * 0.5), v = (y - h * 0.12) / (h * 0.36);
        return u * u + v * v < 1;
      }
      case PATTERN.stripes:
        if (head) return y < h * 0.32 && Math.abs(x - w * 0.5) < w * 0.28 && Math.trunc((x - w * 0.5 + 400) / 8) % 2 === 0;
        if (body) return Math.sin(y * 0.32 + Math.sin(x * 0.08) * 2.2) > 0.45 && Math.abs(x - w * 0.5) > w * 0.16;
        if (tail) return Math.sin(Math.hypot(x - src.pivotX, y - src.pivotY) * 0.42) > 0.35;
        return false;
      case PATTERN.heart:
        return body && heartAt(x, y, w * 0.5, h * 0.40, w * 0.15);
      default:
        return false;
    }
  }

  function regionColor(paint, region, markHere, globalY, star) {
    switch (region) {
      case 2: return markHere && paint.g.pattern === PATTERN.heart ? paint.mark : paint.cream;
      case 3: return paint.pink;
      case 4: return paint.nose;
      case 5: return paint.mark;
      default:
        if (markHere) return paint.mark;
        if (star) return [255, 250, 220];
        if (paint.rainbow) return hsv(30 + (globalY + 140) * 0.9, 0.42, 0.98);
        return paint.base;
    }
  }

  function sample(plane, offset, w, h, x, y) {
    x = Math.min(Math.max(x, 0), w - 1);
    y = Math.min(Math.max(y, 0), h - 1);
    const x0 = Math.trunc(x), y0 = Math.trunc(y);
    const x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    const fx = x - x0, fy = y - y0;
    const at = (xx, yy) => plane[offset + yy * w + xx];
    const top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * fx;
    const bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * fx;
    return top + (bottom - top) * fy;
  }

  const channel = (base, tone) => {
    const v = tone < 1 ? base * (0.62 + 0.38 * tone) : base + (255 - base) * (tone - 1) * 0.45;
    return v < 0 ? 0 : v > 255 ? 255 : v;
  };

  function buildPiece(name, piece, paint, k, mirror) {
    const src = pieces[name];
    const w = src.w, h = src.h, n = w * h;
    const raw = planes(name);
    const ow = Math.max(1, Math.round(w * k)), oh = Math.max(1, Math.round(h * k));
    const canvas = document.createElement('canvas');
    canvas.width = ow;
    canvas.height = oh;
    const context = canvas.getContext('2d');
    const image = context.createImageData(ow, oh);
    const px = image.data;
    for (let oy = 0; oy < oh; ++oy) {
      const sy = (oy + 0.5) / k - 0.5;
      for (let ox = 0; ox < ow; ++ox) {
        const sx = ((mirror ? ow - 1 - ox : ox) + 0.5) / k - 0.5;
        const nx = Math.min(Math.max(Math.round(sx), 0), w - 1), ny = Math.min(Math.max(Math.round(sy), 0), h - 1);
        const regions = raw[2 * n + ny * w + nx];
        const under = regions & 15, top = regions >> 4;
        const a = sample(raw, 0, w, h, sx, sy) / 255;
        if (a <= 0) continue;
        let t = sample(raw, n, w, h, sx, sy) / 127.5;
        const m = sample(raw, 3 * n, w, h, sx, sy) / 255;
        const fur = under === 1 || top === 1;
        const markHere = (fur || top === 2) && marked(paint, piece, src, sx, sy);
        const star = paint.starry && fur && hash3(nx, ny, piece) % 89 === 0;
        if (fur) {
          if (paint.g.coat === 2) t += 0.16 * Math.sin(sx * 0.7) * Math.sin(sy * 0.7);
          else if (paint.g.coat === 1) t += ((hash3(nx, ny >> 1, 3) & 255) / 255 - 0.5) * 0.1;
          if (paint.g.coat === 3 || paint.shaggy) t += ((hash3(nx, Math.trunc(ny / 5), 9) & 255) / 255 - 0.5) * 0.26;
          if (paint.shine) t *= 1.06;
        }
        const globalY = src.y + sy;
        const below = regionColor(paint, under, markHere, globalY, star);
        const above = regionColor(paint, top, markHere, globalY, star);
        const tt = star ? 1.5 : t;
        const i = (oy * ow + ox) * 4;
        for (let c = 0; c < 3; ++c) px[i + c] = channel(below[c] + (above[c] - below[c]) * m, tt);
        px[i + 3] = Math.round(a * (paint.ghost && fur ? 0.62 : 1) * 255);
      }
    }
    context.putImageData(image, 0, 0);
    return canvas;
  }

  function paintFor(genes, flags) {
    const g = unpack(genes);
    if (flags.cupid) {
      g.pattern = PATTERN.heart;
      g.marking = 13;
    }
    return {
      g, seed: genes >>> 0, rainbow: g.base === RAINBOW, starry: g.base === STARRY, ghost: g.base === GHOST,
      base: rgb(COLORS[g.base][1]), mark: rgb(COLORS[g.marking >= RAINBOW ? 4 : g.marking][1]),
      cream: rgb(g.base === GHOST ? 0xF4F8FF : 0xFFF1DE), pink: rgb(0xF6A09E), nose: rgb(0x34242C),
      shine: !!flags.shine, shaggy: !!flags.shaggy,
    };
  }

  // The look of a pet from its profile, as look_of() on the keychain.
  function lookOf(pet) {
    const form = pet.form ?? 0;
    return {
      genes: pet.genes, scale: STAGE_SCALE[Math.min(pet.stage ?? 3, 4)] ?? ADULT_SCALE,
      flags: { shine: form === FORM.golden, shaggy: form === FORM.teen_rough || form === FORM.shaggy, cupid: form === FORM.cupid },
    };
  }

  // ------------------------------------------------------------- face

  function face(context, k, love, eyes) {
    const at = v => v * k;
    const ellipse = (cx, cy, w, h, color, alpha = 1) => {
      context.globalAlpha = alpha;
      context.fillStyle = color;
      context.beginPath();
      context.ellipse(at(cx), at(cy), at(w / 2), at(h / 2), 0, 0, Math.PI * 2);
      context.fill();
      context.globalAlpha = 1;
    };
    const hex = c => '#' + c.toString(16).padStart(6, '0');
    for (const side of [-1, 1]) {
      ellipse(96 + side * 63, 113, 30, 18, '#FF8EA4', 0.43);
      const x = 96 + side * 36, y = 77;
      if (love) {
        const s = 30, r = s * 0.3;
        context.fillStyle = '#FF4F7E';
        context.beginPath();
        context.arc(at(x - s * 0.26), at(y - s * 0.1), at(r), 0, Math.PI * 2);
        context.arc(at(x + s * 0.26), at(y - s * 0.1), at(r), 0, Math.PI * 2);
        context.fill();
        context.beginPath();
        context.moveTo(at(x - s * 0.55), at(y - s * 0.02));
        context.lineTo(at(x + s * 0.55), at(y - s * 0.02));
        context.lineTo(at(x), at(y + s * 0.55));
        context.fill();
      } else {
        ellipse(x, y, 24, 32, '#2A1C24');
        ellipse(x, y + 3, 17, 22, hex(eyeRgb(eyes, side)));
        ellipse(x, y + 4, 9, 12, '#160E12');
        ellipse(x - 4, y - 7, 8, 9, '#FFFFFF');
      }
    }
    context.fillStyle = '#5C1F31';
    context.beginPath();
    context.ellipse(at(96), at(118), at(8.5), at(4.25), 0, 0, Math.PI * 2);
    context.fill();
    context.fillStyle = '#F27D90';
    context.beginPath();
    context.ellipse(at(96), at(124), at(6), at(5.5), 0, 0, Math.PI * 2);
    context.fill();
    context.strokeStyle = '#4A2E34';
    context.lineWidth = Math.max(1, at(3));
    context.lineCap = 'round';
    for (const [cx, from, to] of [[87, 0, 160], [105, 20, 180]]) {
      context.beginPath();
      context.arc(at(cx), at(114), at(9), from * Math.PI / 180, to * Math.PI / 180);
      context.stroke();
    }
  }

  // ------------------------------------------------------------- draw

  // Draws the pet standing on the bottom of the canvas. An adult dog fills
  // the canvas width; younger and smaller pets are drawn smaller.
  async function draw(canvas, pet, options = {}) {
    await ready;
    const context = canvas.getContext('2d');
    context.clearRect(0, 0, canvas.width, canvas.height);
    if (!pet || !valid(pet.genes)) return false;
    const look = lookOf(pet);
    const paint = paintFor(look.genes, look.flags);
    const species = paint.g.species;
    const k = look.scale / ADULT_SCALE * SPECIES_SIZE[species];
    const names = {
      [HEAD]: 'head_' + SPECIES_KEYS[species], [BODY]: paint.g.long ? 'body_dog_long' : 'body_' + SPECIES_KEYS[species],
      [EAR_LEFT]: 'ear_' + EARS[paint.g.ears], [EAR_RIGHT]: 'ear_' + EARS[paint.g.ears], [TAIL]: 'tail_' + TAILS[paint.g.tail],
    };
    const built = {};
    for (const piece of [HEAD, EAR_LEFT, EAR_RIGHT, BODY, TAIL])
      built[piece] = buildPiece(names[piece], piece, paint, k, piece === EAR_RIGHT);
    const ear = pieces[names[EAR_LEFT]];
    const headW = built[HEAD].width;
    const place = {};
    for (const piece of [HEAD, EAR_LEFT, EAR_RIGHT, BODY, TAIL]) {
      const src = pieces[names[piece]];
      let x = src.x * k, y = src.y * k;
      if (piece === EAR_RIGHT) x = headW - ear.x * k - built[EAR_RIGHT].width;
      if (piece === HEAD) x = y = 0;
      if (piece === TAIL && paint.g.long) {
        // Tails are placed for the usual body; a dachshund's is lower and wider.
        const usual = pieces['body_dog'], long = pieces['body_dog_long'];
        x += (long.w - usual.w) / 2 * k;
        y += (long.y + long.h - usual.y - usual.h) * k;
      }
      place[piece] = [x, y];
    }
    // Bounds of the whole pet; the paws stand on the bottom margin.
    let left = 0, right = headW, top = 0, ground = 0;
    for (const piece of [HEAD, EAR_LEFT, EAR_RIGHT, BODY, TAIL]) {
      const [x, y] = place[piece];
      left = Math.min(left, x);
      right = Math.max(right, x + built[piece].width);
      top = Math.min(top, y);
      ground = Math.max(ground, y + built[piece].height);
    }
    const margin = options.margin ?? 6;
    // 300 px: an adult dog with its ears and tail. Tall ears may shrink it to fit.
    const centre = headW / 2;
    const half = Math.max(centre - left, right - centre);
    const zoom = Math.min(options.zoom ?? canvas.width / 300, (canvas.height - margin - 6) / (ground - top),
                          (canvas.width / 2 - 6) / half);
    const originX = canvas.width / 2 - centre * zoom;
    const originY = canvas.height - margin - ground * zoom;
    const order = ear.front ? [TAIL, BODY, HEAD, EAR_LEFT, EAR_RIGHT] : [TAIL, BODY, EAR_LEFT, EAR_RIGHT, HEAD];
    context.save();
    context.imageSmoothingQuality = 'high';
    context.translate(originX, originY);
    context.scale(zoom, zoom);
    for (const piece of order) context.drawImage(built[piece], place[piece][0], place[piece][1]);
    face(context, k, !!options.love, paint.g.eyes);
    context.restore();
    return true;
  }

  return {
    ready, draw, describe, valid, lookOf,
    stageName: stage => STAGES[stage] ?? '',
    formName: form => FORMS[form] ?? '',
    rarityName: level => RARITY[level] ?? '',
  };
})();
