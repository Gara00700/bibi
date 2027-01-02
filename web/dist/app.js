const $ = (selector, root = document) => root.querySelector(selector);
const $$ = (selector, root = document) => [...root.querySelectorAll(selector)];

const SIDE = 466;
const THUMB = 116;
const REACTIONS = [['heart', '❤️'], ['laugh', '😂'], ['think', '🤔'], ['angry', '😠'], ['kiss', '😘']];
const EMOJI = Object.fromEntries(REACTIONS);
const errorMessages = {
  invalid_fields: 'Проверь имя и почту. В пароле нужно не меньше 10 символов.',
  account_exists: 'Аккаунт с такой почтой уже есть. Войди с паролем.',
  wrong_credentials: 'Почта или пароль не совпали.',
  invalid_pair_code: 'Код неверный или истёк. Возьми новый с экрана брелока.',
  device_claimed: 'Этот брелок уже привязан к другой паре.',
  too_many_devices: 'У вашей пары уже два брелока. Отвяжи один, чтобы добавить новый.',
  already_paired: 'Ты уже в паре. Сначала выйди из неё.',
  try_later: 'Слишком много попыток. Попробуй чуть позже.',
  login_required: 'Войди в аккаунт и повтори.',
  invalid_invite: 'Ссылка истекла или уже использована. Попроси новую.',
  own_invite: 'Эту ссылку нужно открыть со второго аккаунта.',
  partner_linked: 'В этой паре уже двое.',
};

const state = {
  name: '',
  partnerName: null,
  canInvite: false,
  photo: null,
  replyTo: null,
  moments: [],
  viewing: null,
  devices: [],
};

// ------------------------------------------------------------------ helpers

let toastTimer;
function toast(message) {
  const node = $('#toast');
  node.textContent = message;
  node.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => node.classList.remove('show'), 2400);
}

function daysWord(n) {
  const tens = n % 100, ones = n % 10;
  if (tens >= 11 && tens <= 14) return 'дней';
  if (ones === 1) return 'день';
  if (ones >= 2 && ones <= 4) return 'дня';
  return 'дней';
}

const monthLabel = new Intl.DateTimeFormat('ru', { month: 'short' });
const momentDate = new Intl.DateTimeFormat('ru', { dateStyle: 'medium', timeStyle: 'short' });
const momentTime = version => Number(BigInt(version) / 1000000n);

async function request(path, data) {
  const response = await fetch('/app-api/' + path, data === undefined ? { cache: 'no-store' } :
    { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(data) });
  if (response.status === 429) throw new Error('try_later');
  const payload = await response.json();
  if (!response.ok) throw new Error(payload.error);
  return payload;
}

function paintRgb565(canvas, buffer, side) {
  const bytes = new DataView(buffer);
  const context = canvas.getContext('2d');
  const pixels = context.createImageData(side, side);
  for (let i = 0; i < pixels.data.length; i += 4) {
    const rgb = bytes.getUint16(i / 2, true);
    pixels.data[i] = ((rgb >> 11) & 31) * 255 / 31;
    pixels.data[i + 1] = ((rgb >> 5) & 63) * 255 / 63;
    pixels.data[i + 2] = (rgb & 31) * 255 / 31;
    pixels.data[i + 3] = 255;
  }
  context.putImageData(pixels, 0, 0);
}

const thumbCache = new Map();
async function drawThumb(canvas, version) {
  let buffer = thumbCache.get(version);
  if (!buffer) {
    const response = await fetch('/app-api/couple/thumb/' + version);
    if (!response.ok) throw new Error('thumb');
    buffer = await response.arrayBuffer();
    thumbCache.set(version, buffer);
  }
  paintRgb565(canvas, buffer, THUMB);
}

async function photoToRgb565(dataUrl) {
  const image = new Image();
  image.src = dataUrl;
  await image.decode();
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = SIDE;
  const context = canvas.getContext('2d', { willReadFrequently: true });
  const scale = Math.max(SIDE / image.naturalWidth, SIDE / image.naturalHeight);
  const width = image.naturalWidth * scale, height = image.naturalHeight * scale;
  context.drawImage(image, (SIDE - width) / 2, (SIDE - height) / 2, width, height);
  const rgba = context.getImageData(0, 0, SIDE, SIDE).data;
  const out = new Uint8Array(SIDE * SIDE * 2);
  for (let source = 0, target = 0; source < rgba.length; source += 4, target += 2) {
    const pixel = ((rgba[source] & 0xf8) << 8) | ((rgba[source + 1] & 0xfc) << 3) | (rgba[source + 2] >> 3);
    out[target] = pixel & 0xff;
    out[target + 1] = pixel >> 8;
  }
  return out;
}

// The home picture: Sofa and Igor; a short cheer after sending something.
function cheer(duration = 2600) {
  const image = $('#heroImage');
  const disc = $('.hero .disc');
  if (!image) return;
  image.src = 'heroes-love.webp';
  disc.classList.add('bounce');
  clearTimeout(cheer.timer);
  cheer.timer = setTimeout(() => {
    image.src = 'heroes-home.webp';
    disc.classList.remove('bounce');
  }, duration);
}

// ------------------------------------------------------------- navigation

function setScreen(name) {
  $$('.screen').forEach(screen => screen.classList.toggle('active', screen.dataset.screen === name));
  $$('.tabbar button').forEach(button => button.classList.toggle('active', button.dataset.tab === name));
  refresh(name);
  window.scrollTo({ top: 0 });
}
$$('[data-tab]').forEach(button => button.addEventListener('click', () => setScreen(button.dataset.tab)));

const refreshPending = new Map();
function refresh(name = $('.screen.active')?.dataset.screen) {
  if (!name || refreshPending.has(name)) return;
  const jobs = name === 'home' || name === 'dates' ? [loadTogether(), loadMoments(), ...(name === 'home' ? [loadFridgeNote()] : [])]
    : name === 'album' ? [loadMoments()]
    : name === 'devices' ? [loadDevices()]
    : name === 'together' ? [loadMoods()]
    : name === 'house' ? [loadHouse()] : [];
  const pending = Promise.allSettled(jobs).finally(() => refreshPending.delete(name));
  refreshPending.set(name, pending);
}

function openSheet(sheet) { sheet.classList.add('open'); sheet.setAttribute('aria-hidden', 'false'); }
function closeSheet(sheet) { sheet.classList.remove('open'); sheet.setAttribute('aria-hidden', 'true'); }
$$('[data-close]').forEach(button => button.addEventListener('click', () => closeSheet(button.closest('.sheet-backdrop'))));
$$('.sheet-backdrop').forEach(backdrop => backdrop.addEventListener('click', event => {
  if (event.target === backdrop) closeSheet(backdrop);
}));

// ------------------------------------------------------------- shared home

const houseGroups = {
  interior: { label: 'Комната', filters: [['Все комнаты', null], ['Зал', [0, 5, 6, 7]], ['Кухня', [1]], ['Ванная', [2]]] },
  clothes: { label: 'Персонаж', filters: [['Оба персонажа', null], ['Софа', [0]], ['Игорь', [1]]] },
};
let houseCategory = 'interior';
let houseData = null;
let houseBusy = false;
let houseVersion = 0;
const pendingPurchases = new Map();
const isClothing = item => item.hero !== null;
const coinsLabel = new Intl.PluralRules('ru');
const houseAtlasColumns = 8;

function coinsText(value) {
  return `${value} ${{ one: 'монета', few: 'монеты', many: 'монет' }[coinsLabel.select(value)]}`;
}

function setHouseCategory(category) {
  houseCategory = category;
  const group = houseGroups[category];
  $('#houseFilterLabel').textContent = group.label;
  $('#houseFilter').replaceChildren(...group.filters.map(([name], index) => new Option(name, index)));
  $$('[data-house-category]').forEach(button =>
    button.setAttribute('aria-pressed', String(button.dataset.houseCategory === category)));
  renderHouse();
}

function renderHouse() {
  const list = $('#houseItems');
  if (!houseData) {
    list.replaceChildren();
    $('#houseWallet').textContent = '';
    return;
  }
  const { coins, items, owned, worn } = houseData;
  $('#houseWallet').textContent = coinsText(coins);
  const slots = houseGroups[houseCategory].filters[Number($('#houseFilter').value)][1];
  const cards = items.filter(item => isClothing(item) === (houseCategory === 'clothes') &&
    (!slots || slots.includes(houseCategory === 'clothes' ? item.hero : item.slot))).map(item => {
    const equipped = worn[item.slot] === item.id;
    const available = owned.includes(item.id);
    const clothing = isClothing(item);
    const card = document.createElement('article');
    card.className = 'house-item';
    const preview = document.createElement('span');
    preview.className = 'house-preview';
    preview.style.setProperty('--item-color', item.color);
    const column = item.id % houseAtlasColumns;
    const row = Math.floor(item.id / houseAtlasColumns);
    const step = 100 / (houseAtlasColumns - 1);
    preview.style.backgroundPosition = `${column * step}% ${row * step}%`;
    preview.setAttribute('aria-hidden', 'true');
    const text = document.createElement('div');
    const name = document.createElement('h2');
    name.textContent = item.name;
    const detail = document.createElement('p');
    detail.className = 'muted';
    detail.textContent = equipped ? (item.slot === 10 || item.slot === 11 ? 'Выбрано для сна' :
      clothing ? 'На персонаже' : 'В комнате') :
      available ? 'Куплено' : coinsText(item.price);
    text.append(name, detail);
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'secondary';
    button.textContent = equipped ? (clothing ? 'Снять' : 'Вернуть') :
      available ? (clothing ? 'Надеть' : 'Применить') : 'Купить';
    button.setAttribute('aria-label', button.textContent + ' ' + item.name);
    button.disabled = houseBusy || (!available && coins < item.price && !pendingPurchases.has(item.id));
    button.addEventListener('click', () => changeHouse(item.id, equipped ? 'remove' : available ? 'wear' : 'buy'));
    card.append(preview, text, button);
    return card;
  });
  list.replaceChildren(...cards);
}

async function loadHouse() {
  if (houseBusy) return;
  const version = houseVersion;
  if (!houseData) $('#houseStatus').textContent = 'Загружаем магазин…';
  try {
    const data = await request('couple/home-shop');
    if (version !== houseVersion) return;
    houseData = data;
    for (const id of houseData.owned) pendingPurchases.delete(id);
    $('#houseStatus').textContent = '';
    $('#houseRetry').hidden = true;
    renderHouse();
  } catch (_) {
    if (version !== houseVersion) return;
    $('#houseStatus').textContent = 'Магазин пока недоступен';
    $('#houseRetry').hidden = false;
  }
}

async function changeHouse(item, action) {
  if (houseBusy) return;
  const version = ++houseVersion;
  houseBusy = true;
  const data = { item, action };
  if (action === 'buy') {
    const op = pendingPurchases.get(item) || crypto.randomUUID().replace(/-/g, '');
    pendingPurchases.set(item, op);
    data.op = op;
  }
  renderHouse();
  try {
    const updated = await request('couple/home-shop', data);
    if (version !== houseVersion) return;
    houseData = { ...houseData, ...updated };
    pendingPurchases.delete(item);
    $('#houseStatus').textContent = updated.reply === 'POOR' ? 'Монет пока не хватает' :
      updated.reply === 'NOT_OWNED' ? 'Этой вещи пока нет в покупках' :
      updated.reply === 'BOUGHT' ? 'Куплено и применено' : 'Сохранено';
  } catch (_) {
    if (version !== houseVersion) return;
    $('#houseStatus').textContent = 'Связь прервалась. Попробуй ещё раз';
    $('#houseRetry').hidden = false;
  } finally {
    if (version === houseVersion) {
      houseBusy = false;
      renderHouse();
    }
  }
}

$$('[data-house-category]').forEach(button => button.addEventListener('click', () =>
  setHouseCategory(button.dataset.houseCategory)));
$('#houseFilter').addEventListener('change', renderHouse);
$('#houseRetry').addEventListener('click', loadHouse);
setHouseCategory(houseCategory);

// ------------------------------------------------------------------- home

let togetherData = { dates: [], togetherSince: null, togetherDays: -1 };
async function loadTogether() {
  try {
    togetherData = await request('couple/together');
  } catch (_) {
    return;
  }
  const days = togetherData.togetherDays;
  $('#togetherDays').textContent = days >= 0 ? days : '♥';
  $('#togetherLabel').textContent = days >= 0 ? `${daysWord(days)} вместе` : 'вместе';
  $('#setTogether').hidden = days >= 0;
  if (togetherData.togetherSince) $('#sinceDate').value = togetherData.togetherSince;
  $('#sinceHint').textContent = days >= 0
    ? `Сегодня ваш ${days + 1}-й день. Брелоки поздравят вас каждые 100 дней и в годовщину.`
    : 'Брелоки покажут, сколько дней вы вместе, и поздравят каждые 100 дней.';
  const now = Date.now();
  const upcoming = togetherData.dates.find(date => date.starts * 1000 > now - 86400000);
  if (upcoming) {
    const left = Math.max(0, Math.ceil((upcoming.starts * 1000 - now) / 86400000));
    $('#nextDate').textContent = left ? `${upcoming.title} — через ${left} ${daysWord(left)}` : `${upcoming.title} — сегодня!`;
  } else {
    $('#nextDate').textContent = '';
  }
  renderDates();
}

async function loadFridgeNote() {
  const panel = $('#receivedFridgeNote');
  try {
    const { note } = await request('couple/fridge-note');
    panel.hidden = !note;
    panel.textContent = note ? [note.message, note.heart ? '♥' : ''].filter(Boolean).join(' ') : '';
  } catch (_) {
    panel.hidden = true;
  }
}

$('#fridgeNoteForm').addEventListener('submit', async event => {
  event.preventDefault();
  const field = $('#fridgeMessage');
  const heart = $('#fridgeHeart');
  const message = field.value.trim();
  if ((!message && !heart.checked) || new TextEncoder().encode(message).length > 96) {
    toast('Добавь сердечко или напиши короткую записку');
    return;
  }
  const button = event.currentTarget.querySelector('button');
  button.disabled = true;
  try {
    await request('couple/fridge-note', { message, heart: heart.checked });
    field.value = '';
    heart.checked = false;
    toast('Записка отправлена');
  } catch (error) {
    toast(error.message === 'no_partner' ? 'Сначала пригласи половинку' : 'Записка не отправилась');
  } finally {
    button.disabled = false;
  }
});

$('#setTogether').addEventListener('click', () => { setScreen('dates'); $('#sinceDate').focus(); });
$('#openPhoto').addEventListener('click', () => openPhoto());
$('#albumAdd').addEventListener('click', () => openPhoto());
$('#latestCard').addEventListener('click', () => {
  const latest = state.moments.find(photo => !photo.locked);
  if (latest) openViewer(latest);
});

$('#thinkingOfYou').addEventListener('click', async () => {
  const button = $('#thinkingOfYou');
  button.disabled = true;
  try {
    await request('couple/together', { action: 'heart' });
    cheer();
    toast(state.partnerName ? `Сердечко летит: ${state.partnerName}` : 'Сердечко отправлено');
  } catch (_) {
    toast('Не получилось. Попробуй ещё раз.');
  } finally {
    button.disabled = false;
  }
});

$('#missYou').addEventListener('click', async () => {
  const button = $('#missYou');
  button.disabled = true;
  try {
    const result = await request('couple/wave', {});
    if (result.ok) {
      cheer();
      toast('«Скучаю» летит на брелок половинки');
    } else {
      toast(`Только что отправляли. Ещё через ${result.wait} с`);
    }
  } catch (_) {
    toast('Не получилось. Нужен брелок половинки и связь.');
  } finally {
    button.disabled = false;
  }
});

// ------------------------------------------------------------------ moods

const INVITES = { 1: ['тянется тебя обнять', 'Прилипай'], 2: ['зовёт гулять на 15 минут', 'Уже в кроссах'],
  3: ['зовёт на чай и созвон', 'Ставлю чайник'] };

async function loadMoods() {
  try {
    const data = await request('couple/moods');
    renderMoods(data.moods);
    const invite = data.invite && INVITES[data.invite.kind];
    $('#inviteCard').hidden = !invite;
    if (invite) {
      $('#inviteTitle').textContent = `${state.partnerName || 'Половинка'} ${invite[0]}`;
      $('#inviteYes').textContent = invite[1];
    }
  } catch (_) {
    // keep what is shown
  }
}

async function answerInvite(answer) {
  try {
    const result = await request('couple/invite/reply', { answer });
    toast(result.reply === 'OK' ? (answer === 1 ? 'Герои уже вместе!' : 'Обнимашка летит') : 'Приглашение уже устарело');
  } catch (_) {
    toast('Не получилось. Попробуй ещё раз.');
  }
  loadMoods();
}
$('#inviteYes').addEventListener('click', () => answerInvite(1));
$('#inviteLater').addEventListener('click', () => answerInvite(2));

$$('[data-invite]').forEach(button => button.addEventListener('click', async () => {
  button.disabled = true;
  try {
    const result = await request('couple/invite', { kind: Number(button.dataset.invite) });
    toast(result.ok ? 'Позвали! Ждём ответа на брелоке' : `Уже позвали. Ещё через ${result.wait} с`);
  } catch (_) {
    toast('Не получилось. Нужен брелок половинки и связь.');
  } finally {
    button.disabled = false;
  }
}));

$('#leaveBox').addEventListener('click', async () => {
  try {
    await request('couple/box', {});
    toast('Сюрприз ждёт в зале на брелоке половинки');
  } catch (_) {
    toast('Не получилось. Нужен брелок половинки и связь.');
  }
});

// together.cpp on the keychain: mood_word(), in this order, 1..8.
const MOODS = [['Радуюсь', '😊'], ['Люблю', '😍'], ['Скучаю', '🥺'], ['Нет сил', '😴'],
  ['Грущу', '😢'], ['Злюсь', '😠'], ['Много дел', '💼'], ['Болею', '🤒']];
const moodText = mood => mood ? `${MOODS[mood.mood - 1][1]} ${MOODS[mood.mood - 1][0]}` : '—';

function renderMoods(moods) {
  $('#moodMine').textContent = moodText(moods?.me);
  $('#moodPartner').textContent = moodText(moods?.partner);
  $('#moodPartnerLabel').textContent = state.partnerName || 'вторая половинка';
  $('#moodChoice').replaceChildren(...MOODS.map(([word, emoji], i) => {
    const button = document.createElement('button');
    const face = document.createElement('span');
    face.textContent = emoji;
    button.append(face, word);
    button.classList.toggle('chosen', moods?.me?.mood === i + 1);
    button.addEventListener('click', async () => {
      try {
        const result = await request('couple/mood', { mood: i + 1 });
        toast(result.delivered ? `Половинка узнает: «${word}»` : 'Сохранили. Брелока половинки пока нет');
        loadMoods();
      } catch (_) {
        toast('Не получилось. Попробуй ещё раз.');
      }
    });
    return button;
  }));
}

// ---------------------------------------------------------------- drawing

// The keychain's palette (together.cpp), so a drawing looks the same on both.
const DRAW_COLORS = ['#FFF4EA', '#FF8A5B', '#FF5E87', '#FFD95A', '#7DDBA3', '#8FB8FF'];
const drawSheet = $('#drawSheet');
const drawCanvas = $('#drawCanvas');
const drawContext = drawCanvas.getContext('2d');
let drawColor = DRAW_COLORS[1], drawLast = null, drawDirty = false;

function clearDrawing() {
  drawContext.fillStyle = '#000';
  drawContext.fillRect(0, 0, SIDE, SIDE);
  drawDirty = false;
}

function drawPoint(event) {
  const box = drawCanvas.getBoundingClientRect();
  return [(event.clientX - box.left) * SIDE / box.width, (event.clientY - box.top) * SIDE / box.height];
}

function drawTo(point) {
  drawContext.strokeStyle = drawColor;
  drawContext.lineWidth = 8;
  drawContext.lineCap = drawContext.lineJoin = 'round';
  drawContext.beginPath();
  drawContext.moveTo(...(drawLast || point));
  drawContext.lineTo(point[0] + (drawLast ? 0 : 0.1), point[1]);
  drawContext.stroke();
  drawLast = point;
  drawDirty = true;
}

drawCanvas.addEventListener('pointerdown', event => {
  drawCanvas.setPointerCapture(event.pointerId);
  drawLast = null;
  drawTo(drawPoint(event));
});
drawCanvas.addEventListener('pointermove', event => { if (drawLast) drawTo(drawPoint(event)); });
['pointerup', 'pointercancel'].forEach(name => drawCanvas.addEventListener(name, () => { drawLast = null; }));

$('#drawPalette').replaceChildren(...DRAW_COLORS.map(color => {
  const button = document.createElement('button');
  button.style.background = color;
  button.setAttribute('aria-label', 'Цвет');
  button.classList.toggle('chosen', color === drawColor);
  button.addEventListener('click', () => {
    drawColor = color;
    $$('#drawPalette button').forEach(other => other.classList.toggle('chosen', other === button));
  });
  return button;
}));

$('#openDrawing').addEventListener('click', () => { clearDrawing(); openSheet(drawSheet); });
$('#drawClear').addEventListener('click', clearDrawing);
$('#drawSend').addEventListener('click', async () => {
  if (!drawDirty) {
    toast('Сначала нарисуй что-нибудь');
    return;
  }
  const button = $('#drawSend');
  button.disabled = true;
  try {
    // The same path as a photo: the drawing arrives on the partner's keychain.
    const response = await fetch('/app-api/couple/photo', {
      method: 'POST', headers: { 'content-type': 'application/x-bibi-rgb565' },
      body: await photoToRgb565(drawCanvas.toDataURL('image/png')),
    });
    if (!response.ok) throw new Error(String(response.status));
    closeSheet(drawSheet);
    toast('Рисунок летит на брелок');
    setScreen('album');
  } catch (_) {
    toast('Не удалось отправить рисунок');
  } finally {
    button.disabled = false;
  }
});

// ------------------------------------------------------------------ album

// Names are not declined, so texts put them after a separator.
function photoTitle(photo) {
  if (photo.sender === 'me') return 'Твоё фото';
  return photo.sender === 'partner' && state.partnerName ? `Фото · ${state.partnerName}` : 'Фото';
}

let momentsRequest = 0;
let momentsKey = '';
async function loadMoments(force = false) {
  const id = ++momentsRequest;
  let photos;
  try {
    ({ photos } = await request('couple/moments'));
  } catch (_) {
    if (id === momentsRequest) $('#albumStatus').textContent = 'Не удалось загрузить альбом.';
    return;
  }
  if (id !== momentsRequest) return;
  const key = JSON.stringify(photos);
  if (key === momentsKey && !force) return;
  momentsKey = key;
  state.moments = photos;
  $('#albumStatus').textContent = photos.length ? '' : 'Здесь будут ваши фото. Отправь первое!';
  $('#albumGrid').replaceChildren(...photos.map(photo => {
    const tile = document.createElement('button');
    tile.className = 'tile-photo' + (photo.locked ? ' locked' : '');
    tile.setAttribute('aria-label', `${photoTitle(photo)}, ${momentDate.format(momentTime(photo.version))}`);
    if (photo.locked) {
      tile.textContent = '✉';
    } else {
      const canvas = document.createElement('canvas');
      canvas.width = canvas.height = THUMB;
      tile.append(canvas);
      drawThumb(canvas, photo.version).catch(() => {});
    }
    if (photo.sender) {
      const who = document.createElement('span');
      who.className = 'who ' + photo.sender;
      who.textContent = (photo.sender === 'me' ? state.name : state.partnerName || '♥').slice(0, 1).toUpperCase();
      tile.append(who);
    }
    if (photo.reaction) {
      const mood = document.createElement('span');
      mood.className = 'mood';
      mood.textContent = EMOJI[photo.reaction] || '';
      tile.append(mood);
    }
    tile.addEventListener('click', () => openViewer(photo));
    return tile;
  }));
  const latest = photos.find(photo => !photo.locked);
  $('#latestCard').hidden = !latest;
  if (latest) {
    $('#latestTitle').textContent = latest.sender === 'me' ? 'Твоё последнее фото' : photoTitle(latest);
    $('#latestMeta').textContent = momentDate.format(momentTime(latest.version)) +
      (latest.reaction ? ' · ' + EMOJI[latest.reaction] :
        latest.sender === 'me' ? (latest.delivered ? ' · доставлено' : ' · в пути') : '');
    drawThumb($('#latestThumb'), latest.version).catch(() => {});
  }
  const select = $('#datePhoto');
  const chosen = select.value;
  select.replaceChildren(new Option('Без фото', ''), ...photos.filter(photo => !photo.locked)
    .map(photo => new Option(momentDate.format(momentTime(photo.version)), photo.version)));
  select.value = chosen;
  if (state.viewing) {
    const fresh = photos.find(photo => photo.version === state.viewing.version);
    if (fresh) renderViewerMeta(fresh);
  }
}

const viewerSheet = $('#viewerSheet');
let viewerDownload;
async function openViewer(photo) {
  renderViewerMeta(photo);
  openSheet(viewerSheet);
  const canvas = $('#viewerPhoto');
  canvas.hidden = photo.locked;
  $('#viewerLocked').hidden = !photo.locked;
  if (photo.locked) return;
  viewerDownload?.abort();
  const controller = new AbortController();
  viewerDownload = controller;
  canvas.getContext('2d').clearRect(0, 0, SIDE, SIDE);
  try {
    const response = await fetch('/app-api/couple/photo/' + photo.version, { signal: controller.signal });
    if (!response.ok) throw new Error('photo');
    const buffer = await response.arrayBuffer();
    if (state.viewing?.version === photo.version) paintRgb565(canvas, buffer, SIDE);
  } catch (error) {
    if (error.name !== 'AbortError') $('#viewerMeta').textContent = 'Не удалось загрузить фото.';
  }
}

function renderViewerMeta(photo) {
  state.viewing = photo;
  $('#viewerTitle').textContent = photo.locked ? 'Сюрприз' : photoTitle(photo);
  const when = momentDate.format(momentTime(photo.version));
  $('#viewerMeta').textContent = photo.locked ? `Откроется ${momentDate.format(photo.unlockAt * 1000)}` :
    photo.sender === 'me' ? `${when} · ${photo.delivered === null ? 'второго брелока пока нет' :
      photo.delivered ? 'доставлено' : 'ждёт доставки'}` : when;
  // You react to the other person's photos; on your own you see their reaction.
  const mine = photo.sender !== 'me';
  const reactions = $('#viewerReactions');
  reactions.hidden = photo.locked || (!mine && !photo.partnerReaction);
  reactions.replaceChildren(...(mine ? REACTIONS : REACTIONS.filter(([kind]) => kind === photo.partnerReaction))
    .map(([kind, emoji]) => {
      const button = document.createElement('button');
      button.textContent = emoji;
      button.setAttribute('aria-label', kind);
      button.classList.toggle('chosen', (mine ? photo.myReaction : photo.partnerReaction) === kind);
      button.disabled = !mine;
      if (mine) button.addEventListener('click', () => react(photo, kind));
      return button;
    }));
  $('#viewerReply').hidden = photo.locked;
  $('#viewerParent').hidden = !state.moments.some(item => item.version === photo.replyTo);
}

async function react(photo, kind) {
  try {
    await request('couple/together', { action: 'react', version: photo.version, kind });
    photo.myReaction = photo.reaction = kind;
    renderViewerMeta(photo);
    loadMoments(true);
  } catch (_) {
    toast('Не удалось отправить реакцию');
  }
}

$('#viewerReply').addEventListener('click', () => {
  const version = state.viewing?.version;
  closeSheet(viewerSheet);
  openPhoto(version);
});
$('#viewerParent').addEventListener('click', () => {
  const parent = state.moments.find(item => item.version === state.viewing?.replyTo);
  if (parent) openViewer(parent);
});

// ------------------------------------------------------------- send photo

const photoSheet = $('#photoSheet');
function openPhoto(replyTo = null) {
  state.replyTo = replyTo;
  $('#photoReplyHint').hidden = !replyTo;
  $('#photoReplyHint').textContent = replyTo ? 'Ответ на фото от ' + momentDate.format(momentTime(replyTo)) : '';
  openSheet(photoSheet);
}

$('#photoInput').addEventListener('change', event => {
  const input = event.currentTarget;
  const file = input.files[0];
  if (!file) return;
  state.photo = null;
  $('#sendPhoto').disabled = true;
  $('#photoDrop').classList.remove('loaded');
  const reader = new FileReader();
  reader.addEventListener('load', () => {
    if (input.files[0] !== file) return;
    state.photo = reader.result;
    $('#photoPreview').src = state.photo;
    $('#photoDrop').classList.add('loaded');
    $('#sendPhoto').disabled = false;
  });
  reader.addEventListener('error', () => toast('Не удалось прочитать фото'));
  reader.readAsDataURL(file);
});

$('#sendPhoto').addEventListener('click', async () => {
  const photo = state.photo;
  if (!photo) return;
  const unlockInput = $('#photoUnlock');
  const unlock = unlockInput.value ? Math.floor(new Date(unlockInput.value).getTime() / 1000) : 0;
  if (unlockInput.value && (!unlock || unlock <= Date.now() / 1000)) {
    toast('Выбери время в будущем');
    return;
  }
  const button = $('#sendPhoto');
  button.disabled = true;
  button.textContent = 'Отправляем…';
  try {
    const response = await fetch('/app-api/couple/photo', {
      method: 'POST',
      headers: {
        'content-type': 'application/x-bibi-rgb565',
        ...(state.replyTo ? { 'X-BIBI-Reply': state.replyTo } : {}),
        ...(unlock ? { 'X-BIBI-Unlock': String(unlock) } : {}),
      },
      body: await photoToRgb565(photo),
    });
    if (!response.ok) throw new Error(String(response.status));
    closeSheet(photoSheet);
    unlockInput.value = '';
    state.replyTo = state.photo = null;
    $('#photoInput').value = '';
    $('#photoDrop').classList.remove('loaded');
    toast(unlock ? 'Сюрприз ждёт своего часа' : 'Фото летит на брелок');
    setScreen('album');
  } catch (_) {
    toast('Не удалось отправить фото');
  } finally {
    button.textContent = 'Отправить';
    button.disabled = !state.photo;
  }
});

// ------------------------------------------------------------------ dates

function renderDates() {
  const now = Date.now();
  $('#datesList').replaceChildren(...togetherData.dates.map(date => {
    const item = document.createElement('li');
    const day = new Date(date.starts * 1000);
    const when = document.createElement('span');
    when.className = 'when';
    const month = document.createElement('small');
    month.textContent = monthLabel.format(day).replace('.', '');
    when.append(String(day.getDate()), month);
    const what = document.createElement('span');
    what.className = 'what';
    const title = document.createElement('b');
    title.textContent = date.title;
    const meta = document.createElement('small');
    const left = Math.ceil((date.starts * 1000 - now) / 86400000);
    meta.textContent = date.starts * 1000 < now - 86400000 ? 'уже было' : left > 0 ? `через ${left} ${daysWord(left)}` : 'сегодня!';
    what.append(title, meta);
    const remove = document.createElement('button');
    remove.textContent = '×';
    remove.setAttribute('aria-label', 'Удалить дату');
    remove.addEventListener('click', async () => {
      try {
        togetherData.dates = (await request('couple/together', { action: 'remove_date', id: date.id })).dates;
        renderDates();
      } catch (_) { toast('Не удалось удалить'); }
    });
    item.append(when, what, remove);
    return item;
  }));
}

$('#sinceForm').addEventListener('submit', async event => {
  event.preventDefault();
  try {
    const result = await request('couple/together', { action: 'since', date: $('#sinceDate').value });
    toast(`${result.togetherDays} ${daysWord(result.togetherDays)} вместе!`);
    cheer();
    loadTogether();
  } catch (_) {
    toast('Проверь дату: она должна быть не позже сегодняшней');
  }
});

$('#dateForm').addEventListener('submit', async event => {
  event.preventDefault();
  const form = event.currentTarget;
  const starts = Math.floor(new Date($('#dateWhen').value + 'T00:00:00').getTime() / 1000);
  try {
    togetherData.dates = (await request('couple/together', {
      action: 'date', title: $('#dateTitle').value, starts, photo: $('#datePhoto').value,
    })).dates;
    renderDates();
    form.reset();
    toast('Дата сохранена. Брелоки напомнят о ней.');
  } catch (_) {
    toast('Не получилось. Проверь название и день.');
  }
});

// ---------------------------------------------------------------- devices

async function loadDevices() {
  let status;
  try {
    status = await request('couple/status');
  } catch (_) {
    return;
  }
  state.devices = status.devices;
  $('#photoDisplaySeconds').value = String(status.photoDisplaySeconds);
  const partner = state.partnerName;
  $('#deviceList').replaceChildren(...status.devices.map(device => {
    const card = document.createElement('article');
    card.className = 'device' + (device.online ? ' online' : '');
    const ring = document.createElement('span');
    ring.className = 'ring';
    const name = document.createElement('b');
    name.textContent = device.holder === 'me' ? 'Твой брелок' :
      device.holder === 'partner' ? `Брелок: ${partner || 'партнёр'}` : device.code;
    const meta = document.createElement('small');
    meta.textContent = [device.online ? 'на связи' : 'не в сети', device.code,
      device.firmware ? `прошивка ${device.firmware}` : ''].filter(Boolean).join(' · ');
    const actions = document.createElement('div');
    actions.className = 'actions';
    // Whose keychain is it: photos from that person do not pop up on it.
    for (const [holder, label] of [['me', 'Мой'], ...(partner ? [['partner', partner]] : [])]) {
      const chip = document.createElement('button');
      chip.textContent = label;
      chip.classList.toggle('chosen', device.holder === holder);
      chip.setAttribute('aria-pressed', String(device.holder === holder));
      if (device.holder !== holder) chip.addEventListener('click', () => changeDevice(device.code, { holder }));
      actions.append(chip);
    }
    const remove = document.createElement('button');
    remove.className = 'danger';
    remove.textContent = 'Отвязать';
    remove.addEventListener('click', () => {
      if (confirm('Отвязать этот брелок? Он покажет новый код привязки.')) changeDevice(device.code, { remove: true });
    });
    actions.append(remove);
    card.append(ring, name, meta, actions);
    return card;
  }));
  $('#addDevice').hidden = status.devices.length >= 2;
}

async function changeDevice(code, data) {
  try {
    const session = await request('couple/devices/' + code, data);
    if (!session.paired) location.reload();
    loadDevices();
  } catch (_) {
    toast('Не получилось. Попробуй ещё раз.');
  }
}

$('#photoDisplaySeconds').addEventListener('change', async event => {
  try {
    await request('couple/display', { photoDisplaySeconds: Number(event.currentTarget.value) });
    $('#photoDisplayStatus').textContent = 'Сохранено. Применится к следующему фото.';
  } catch (_) {
    $('#photoDisplayStatus').textContent = 'Не удалось сохранить.';
  }
});

const pairSheet = $('#pairSheet');
$('#addDevice').addEventListener('click', () => openSheet(pairSheet));
$('#addDeviceForm').addEventListener('submit', async event => {
  event.preventDefault();
  $('#addDeviceError').textContent = '';
  try {
    await request('pair', { code: $('#addDeviceCode').value });
    closeSheet(pairSheet);
    $('#addDeviceCode').value = '';
    toast('Брелок привязан');
    loadDevices();
  } catch (error) {
    $('#addDeviceError').textContent = errorMessages[error.message] || 'Не получилось привязать.';
  }
});

const inviteSheet = $('#inviteSheet');
$('#inviteButton').addEventListener('click', () => openSheet(inviteSheet));
$('#copyCode').addEventListener('click', async () => {
  const button = $('#copyCode'), link = $('#inviteLink');
  if (!link.value) {
    button.disabled = true;
    try {
      const { token } = await request('invite', {});
      link.value = location.origin + '/#invite=' + token;
      link.hidden = false;
      button.textContent = 'Скопировать ссылку';
      $('#inviteStatus').textContent = 'Отправь ссылку своей половинке. Она действует 24 часа.';
    } catch (error) {
      $('#inviteStatus').textContent = errorMessages[error.message] || 'Не удалось создать приглашение.';
    } finally {
      button.disabled = false;
    }
    return;
  }
  try {
    await navigator.clipboard.writeText(link.value);
    toast('Ссылка скопирована');
  } catch (_) {
    link.select();
  }
});

// ------------------------------------------------- Wi-Fi over Bluetooth

const BLE_SERVICE = 'd8c50000-7c63-4a74-9b2a-38f9b7452100';
const BLE_SSID = 'd8c50001-7c63-4a74-9b2a-38f9b7452100';
const BLE_PASSWORD = 'd8c50002-7c63-4a74-9b2a-38f9b7452100';
const BLE_COMMAND = 'd8c50003-7c63-4a74-9b2a-38f9b7452100';
const BLE_STATUS = 'd8c50004-7c63-4a74-9b2a-38f9b7452100';
const wifiSheet = $('#wifiSheet');
let ble = null;

function bleState(title, subtitle, connected = false) {
  const node = $('#bleState');
  node.classList.toggle('connected', connected);
  $('b', node).textContent = title;
  $('small', node).textContent = subtitle;
}

$('#wifiSetupButton').addEventListener('click', () => openSheet(wifiSheet));
async function connectBluetooth() {
  if (!navigator.bluetooth) {
    bleState('Bluetooth недоступен', 'Нужен Chrome или Edge на Android, macOS или Windows');
    return;
  }
  const button = $('#connectBibi');
  button.disabled = true;
  button.textContent = 'Ищем брелок…';
  try {
    const device = await navigator.bluetooth.requestDevice({ filters: [{ namePrefix: 'BIBI-' }], optionalServices: [BLE_SERVICE] });
    const service = await (await device.gatt.connect()).getPrimaryService(BLE_SERVICE);
    ble = {
      ssid: await service.getCharacteristic(BLE_SSID),
      password: await service.getCharacteristic(BLE_PASSWORD),
      command: await service.getCharacteristic(BLE_COMMAND),
      status: await service.getCharacteristic(BLE_STATUS),
    };
    device.addEventListener('gattserverdisconnected', () => {
      ble = null;
      $('#sendWifi').disabled = true;
      button.disabled = false;
      button.textContent = 'Найти брелок';
    });
    $('#sendWifi').disabled = false;
    bleState(device.name || 'Брелок найден', 'Введи сеть и пароль', true);
    button.textContent = 'Подключено';
  } catch (_) {
    bleState('Брелок не найден', 'Открой на брелоке PWR → Wi‑Fi и попробуй ещё раз');
    button.disabled = false;
    button.textContent = 'Найти брелок';
  }
}
$('#connectBibi').addEventListener('click', connectBluetooth);

$('#wifiForm').addEventListener('submit', async event => {
  event.preventDefault();
  if (!ble) return connectBluetooth();
  const ssid = $('#wifiSsid').value.trim();
  if (!ssid) return;
  const button = $('#sendWifi');
  button.disabled = true;
  try {
    const encoder = new TextEncoder();
    try {
      await ble.ssid.writeValueWithResponse(encoder.encode(ssid));
      await ble.password.writeValueWithResponse(encoder.encode($('#wifiPassword').value));
      // 1: the keychain decides, 2: the phone's hotspot, 3: home. Builds before 16 know only 1.
      const kind = Number($('#wifiKind').value) || 1;
      try {
        await ble.command.writeValueWithResponse(Uint8Array.of(kind));
      } catch (error) {
        if (kind === 1) throw error;
        await ble.command.writeValueWithResponse(Uint8Array.of(1));
      }
    } catch (_) {
      bleState('Брелок не принял сеть', 'Открой на брелоке PWR → Wi‑Fi', true);
      return;
    }
    bleState('Сеть передана', 'Брелок проверяет подключение…', true);
    // BIBI tests the network before saving it, which takes up to ~12 s.
    let status = 'connecting';
    for (let attempt = 0; attempt < 16 && status.startsWith('connecting'); attempt++) {
      await new Promise(resolve => setTimeout(resolve, 1200));
      try {
        status = new TextDecoder().decode((await ble.status.readValue()).buffer);
      } catch (_) {
        status = 'closed';  // BIBI closes Bluetooth a few seconds after success.
      }
    }
    if (status.startsWith('connected')) {
      bleState('Брелок в сети', ssid, true);
      toast('Wi‑Fi сохранён на брелоке');
      setTimeout(() => closeSheet(wifiSheet), 900);
    } else if (status === 'closed') {
      bleState('Связь закрыта', 'Результат виден на экране брелока');
    } else {
      bleState('Не подключился', 'Проверь пароль и что сеть 2,4 ГГц', true);
    }
  } finally {
    button.disabled = !ble;
  }
});

// --------------------------------------------------------- account flow

const registration = $('#registration');
const app = $('#app');
let accountMode = 'register';
let pendingPair = /^#pair=([A-Z2-9]{8})$/i.exec(location.hash)?.[1] || '';
let pendingInvite = /^#invite=([A-Za-z0-9_-]{32})$/.exec(location.hash)?.[1] || '';

function clearHash() { history.replaceState(null, '', location.pathname + location.search); }

function showStep(step) {
  app.inert = true;
  registration.classList.add('open');
  registration.setAttribute('aria-hidden', 'false');
  registration.classList.toggle('landing', step === 'welcome');
  if (registration.dataset.step && registration.dataset.step !== step) registration.scrollTop = 0;
  registration.dataset.step = step;
  $$('.step').forEach(item => item.classList.toggle('active', item.dataset.registerStep === step));
}

function showAccount(mode) {
  accountMode = mode;
  const creating = mode === 'register';
  $('#nameField').hidden = !creating;
  $('#registerName').required = creating;
  $('#registerPassword').autocomplete = creating ? 'new-password' : 'current-password';
  $('#accountTitle').textContent = pendingInvite ? 'Приглашение в пару' : creating ? 'Создай аккаунт' : 'Вход';
  $('#accountSubmit').textContent = creating ? 'Создать аккаунт' : 'Войти';
  $('#switchAccountMode').textContent = creating ? 'Уже есть аккаунт? Войти' : 'Создать аккаунт';
  $('#accountError').textContent = '';
  showStep('account');
}

function applySession(session) {
  state.name = session.name || '';
  state.partnerName = session.partnerName || null;
  state.canInvite = !!session.canInvite;
  $('#profileButton').textContent = state.name.slice(0, 1).toUpperCase() || 'Б';
  $('#coupleNames').textContent = state.partnerName ? `${state.name} & ${state.partnerName}` : state.name;
  $('#inviteButton').hidden = !state.canInvite;
}

function openApp() {
  registration.classList.remove('open');
  registration.setAttribute('aria-hidden', 'true');
  app.inert = false;
  setScreen('home');
}

function useSession(session) {
  applySession(session);
  if (session.paired) {
    if (pendingPair) {
      // Already in a couple: this QR belongs to a second keychain.
      request('pair', { code: pendingPair }).then(() => toast('Брелок привязан')).catch(error =>
        toast(errorMessages[error.message] || 'Не удалось привязать брелок'));
    }
    if (pendingPair || pendingInvite) clearHash();
    pendingPair = pendingInvite = '';
    openApp();
    return;
  }
  if (session.name) {
    if (pendingInvite) return showStep('invite');
    if (pendingPair) $('#deviceCode').value = pendingPair;
    return showStep('pair');
  }
  if (pendingPair || pendingInvite) showAccount('register');
  else showStep('welcome');
}

async function runForm(form, errorNode, submit) {
  const button = $('button', form);
  button.disabled = true;
  errorNode.textContent = '';
  try {
    await submit();
  } catch (error) {
    errorNode.textContent = errorMessages[error.message] || 'Сервер Биби недоступен. Попробуй ещё раз.';
  } finally {
    button.disabled = false;
  }
}

async function linkDevice(code) {
  const session = await request('pair', { code });
  applySession(session);
  pendingPair = '';
  clearHash();
  showStep('success');
}

async function joinInvite() {
  const session = await request('join', { token: pendingInvite });
  pendingInvite = '';
  clearHash();
  useSession(session);
}

$('#startRegistration').addEventListener('click', () => showAccount('register'));
$('[data-create-account]').addEventListener('click', () => showAccount('register'));
$('[data-login-link]').addEventListener('click', event => { event.preventDefault(); showAccount('login'); });
$('#existingAccount').addEventListener('click', () => showAccount('login'));
$('#switchAccountMode').addEventListener('click', () => showAccount(accountMode === 'register' ? 'login' : 'register'));
$('#accountBack').addEventListener('click', () => showStep('welcome'));
$('#accountForm').addEventListener('submit', event => {
  event.preventDefault();
  runForm(event.currentTarget, $('#accountError'), async () => {
    const session = await request(accountMode, {
      name: $('#registerName').value.trim(),
      email: $('#registerEmail').value.trim(),
      password: $('#registerPassword').value,
    });
    $('#registerPassword').value = '';
    if (pendingInvite) {
      try { await joinInvite(); } catch (error) {
        useSession(session);
        $('#joinError').textContent = errorMessages[error.message] || 'Не удалось принять приглашение.';
      }
      return;
    }
    if (pendingPair && !session.paired) {
      try { await linkDevice(pendingPair); } catch (error) {
        useSession(session);
        $('#codeError').textContent = errorMessages[error.message] || 'Не удалось привязать брелок.';
      }
      return;
    }
    useSession(session);
  });
});
$('#pairForm').addEventListener('submit', event => {
  event.preventDefault();
  runForm(event.currentTarget, $('#codeError'), () => linkDevice($('#deviceCode').value));
});
$('#joinForm').addEventListener('submit', event => {
  event.preventDefault();
  runForm(event.currentTarget, $('#joinError'), joinInvite);
});
$('#finishRegistration').addEventListener('click', openApp);

async function signOut() {
  try {
    await request('logout', {});
  } finally {
    location.reload();
  }
  ++houseVersion;
  houseBusy = false;
  houseData = null;
  pendingPurchases.clear();
  $('#houseStatus').textContent = '';
  $('#houseRetry').hidden = true;
  setHouseCategory('interior');
}
['#pairLogout', '#inviteLogout', '#signOutButton'].forEach(selector => $(selector).addEventListener('click', signOut));
$('#profileButton').addEventListener('click', () => toast(state.name ? `Аккаунт: ${state.name}` : 'Биби'));

request('session').then(useSession).catch(() => showStep('welcome'));

// Keep the open screen fresh while the page is visible.
setInterval(() => {
  if (!app.inert && !document.hidden) refresh();
}, 3500);
document.addEventListener('visibilitychange', () => { if (!document.hidden && !app.inert) refresh(); });
