const $ = (selector, root = document) => root.querySelector(selector);
const $$ = (selector, root = document) => [...root.querySelectorAll(selector)];

const state = {
  photo: null,
  replyTo: null,
};

const DEVICE_IMAGE_SIZE = 466;

async function photoToRgb565(dataUrl, size = DEVICE_IMAGE_SIZE) {
  const image = new Image();
  image.src = dataUrl;
  await image.decode();

  const canvas = document.createElement('canvas');
  canvas.width = size;
  canvas.height = size;
  const context = canvas.getContext('2d', { willReadFrequently: true });
  const scale = Math.max(size / image.naturalWidth, size / image.naturalHeight);
  const width = image.naturalWidth * scale;
  const height = image.naturalHeight * scale;
  context.drawImage(image, (size - width) / 2, (size - height) / 2, width, height);

  const rgba = context.getImageData(0, 0, size, size).data;
  const rgb565 = new Uint8Array(size * size * 2);
  for (let source = 0, target = 0; source < rgba.length; source += 4, target += 2) {
    const pixel = ((rgba[source] & 0xf8) << 8)
      | ((rgba[source + 1] & 0xfc) << 3)
      | (rgba[source + 2] >> 3);
    rgb565[target] = pixel & 0xff;
    rgb565[target + 1] = pixel >> 8;
  }
  return rgb565;
}

let toastTimer;
function toast(message) {
  const node = $('#toast');
  node.textContent = message;
  node.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => node.classList.remove('show'), 2200);
}

function setScreen(name) {
  $$('.screen').forEach(screen => screen.classList.toggle('active', screen.dataset.screen === name));
  $$('.tabbar button').forEach(button => button.classList.toggle('active', button.dataset.tab === name));
  if (name === 'moments') loadMoments();
  if (name === 'home') loadTogether();
  if (name === 'device') updateConnection();
}

$$('[data-tab]').forEach(button => button.addEventListener('click', () => setScreen(button.dataset.tab)));

function petEmotion(kind, message, duration = 1500) {
  const pet = $('#pet');
  pet.classList.remove('happy', 'excited', 'sleepy');
  if (kind) pet.classList.add(kind);
  $('#speech').textContent = message;
  window.clearTimeout(petEmotion.timer);
  petEmotion.timer = window.setTimeout(() => {
    pet.classList.remove('happy', 'excited', 'sleepy');
    $('#speech').textContent = 'Я здесь. Вместе с вами 💜';
  }, duration);
}

const photoSheet = $('#photoSheet');
const inviteSheet = $('#inviteSheet');
const wifiSheet = $('#wifiSheet');
function openSheet(sheet) { sheet.classList.add('open'); sheet.setAttribute('aria-hidden', 'false'); }
function closeSheet(sheet) { sheet.classList.remove('open'); sheet.setAttribute('aria-hidden', 'true'); }
function openPhoto(replyTo = null) {
  state.replyTo = replyTo;
  $('#photoReplyHint').hidden = !replyTo;
  $('#photoReplyHint').textContent = replyTo ? 'Ответ на фото от ' + dateForMoment(replyTo) : '';
  openSheet(photoSheet);
}
['#openCamera', '#momentsAdd'].forEach(selector => $(selector).addEventListener('click', () => openPhoto()));
$('#inviteButton').addEventListener('click', openPartnerInvite);
$('#wifiSetupButton').addEventListener('click', () => openSheet(wifiSheet));
$$('[data-close]').forEach(button => button.addEventListener('click', () => closeSheet(button.closest('.sheet-backdrop'))));
$$('.sheet-backdrop').forEach(backdrop => backdrop.addEventListener('click', event => {
  if (event.target === backdrop) closeSheet(backdrop);
}));

const BIBI_BLE_SERVICE = 'd8c50000-7c63-4a74-9b2a-38f9b7452100';
const BIBI_BLE_SSID = 'd8c50001-7c63-4a74-9b2a-38f9b7452100';
const BIBI_BLE_PASSWORD = 'd8c50002-7c63-4a74-9b2a-38f9b7452100';
const BIBI_BLE_COMMAND = 'd8c50003-7c63-4a74-9b2a-38f9b7452100';
const BIBI_BLE_STATUS = 'd8c50004-7c63-4a74-9b2a-38f9b7452100';
let bibiBle = null;

function showBleState(title, subtitle, connected = false) {
  const node = $('#bleState');
  node.classList.toggle('connected', connected);
  $('b', node).textContent = title;
  $('small', node).textContent = subtitle;
}

async function connectBibiBluetooth() {
  if (!navigator.bluetooth) {
    toast('Открой приложение в Chrome или Edge с Bluetooth');
    showBleState('Bluetooth недоступен', 'Нужен Chrome/Edge на Android, macOS или Windows');
    return;
  }
  const button = $('#connectBibi');
  button.disabled = true;
  button.textContent = 'Ищем BIBI…';
  try {
    const device = await navigator.bluetooth.requestDevice({
      filters: [{ namePrefix: 'BIBI-' }],
      optionalServices: [BIBI_BLE_SERVICE],
    });
    const server = await device.gatt.connect();
    const service = await server.getPrimaryService(BIBI_BLE_SERVICE);
    bibiBle = {
      device,
      ssid: await service.getCharacteristic(BIBI_BLE_SSID),
      password: await service.getCharacteristic(BIBI_BLE_PASSWORD),
      command: await service.getCharacteristic(BIBI_BLE_COMMAND),
      status: await service.getCharacteristic(BIBI_BLE_STATUS),
    };
    device.addEventListener('gattserverdisconnected', () => {
      bibiBle = null;
      $('#sendWifi').disabled = true;
      showBleState('BIBI отключён', 'Нажми «Найти» ещё раз');
    });
    $('#sendWifi').disabled = false;
    showBleState(device.name || 'BIBI найден', 'Bluetooth подключён — введи данные Wi‑Fi', true);
    button.textContent = 'BIBI подключён';
  } catch (error) {
    console.error(error);
    showBleState('BIBI не найден', 'На BIBI открой PWR → Биби → Настройка Wi‑Fi и попробуй ещё раз');
    button.disabled = false;
    button.textContent = 'Найти BIBI по Bluetooth';
  }
}

$('#connectBibi').addEventListener('click', connectBibiBluetooth);
$('#wifiForm').addEventListener('submit', async event => {
  event.preventDefault();
  if (!bibiBle) return connectBibiBluetooth();
  const ssid = $('#wifiSsid').value.trim();
  const password = $('#wifiPassword').value;
  if (!ssid) return;
  const button = $('#sendWifi');
  button.disabled = true;
  button.textContent = 'Передаём настройки…';
  try {
    const encoder = new TextEncoder();
    try {
      await bibiBle.ssid.writeValueWithResponse(encoder.encode(ssid));
      await bibiBle.password.writeValueWithResponse(encoder.encode(password));
      await bibiBle.command.writeValueWithResponse(Uint8Array.of(1));
    } catch (error) {
      // BIBI accepts Wi-Fi only while its own Wi-Fi setup screen is open.
      console.error(error);
      showBleState('BIBI не принял настройки', 'Открой на BIBI PWR → Биби → Настройка Wi‑Fi', true);
      button.disabled = false;
      button.textContent = 'Повторить';
      return;
    }
    showBleState('Настройки переданы', 'BIBI проверяет сеть…', true);
    // BIBI tests the network before saving it, which takes up to ~12 s.
    let status = 'connecting';
    for (let attempt = 0; attempt < 16 && status.startsWith('connecting'); attempt++) {
      await new Promise(resolve => setTimeout(resolve, 1200));
      try {
        status = new TextDecoder().decode((await bibiBle.status.readValue()).buffer);
      } catch (error) {
        // BIBI closes Bluetooth a few seconds after a successful setup.
        status = 'closed';
      }
    }
    if (status === 'closed') {
      showBleState('Связь закрыта', 'Посмотри на экран BIBI: там виден результат', true);
      button.disabled = false;
      button.textContent = 'Повторить';
      return;
    }
    if (status.startsWith('connected')) {
      showBleState('BIBI в сети', status.split(':')[1] || ssid, true);
      toast('BIBI подключён к Wi‑Fi');
      localStorage.setItem('bibi-wifi-name', ssid);
      const wifiLabel = $$('.device-info div').find(row => $('span', row)?.textContent === 'Wi‑Fi');
      if (wifiLabel) $('strong', wifiLabel).textContent = ssid;
      setTimeout(() => closeSheet(wifiSheet), 900);
    } else {
      showBleState('Не удалось подключиться', 'Проверь имя сети и пароль');
      button.disabled = false;
      button.textContent = 'Повторить подключение';
    }
  } catch (error) {
    console.error(error);
    showBleState('Связь прервалась', 'Подключи BIBI по Bluetooth ещё раз');
    button.disabled = false;
    button.textContent = 'Повторить';
  }
});

$('#photoInput').addEventListener('change', event => {
  const input = event.currentTarget;
  const file = input.files[0];
  if (!file) return;
  state.photo = null;
  $('#sendPhoto').disabled = true;
  $('#photoPreview').removeAttribute('src');
  $('#photoDrop').classList.remove('loaded');
  const reader = new FileReader();
  reader.addEventListener('load', () => {
    if (input.files[0] !== file) return;
    state.photo = reader.result;
    $('#photoPreview').src = state.photo;
    $('#photoDrop').classList.add('loaded');
    $('#sendPhoto').disabled = false;
  });
  reader.addEventListener('error', () => {
    if (input.files[0] === file) toast('Не удалось прочитать фото');
  });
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
  const sendButton = $('#sendPhoto');
  sendButton.disabled = true;
  sendButton.textContent = 'Отправляем на BIBI…';

  try {
    const rgb565 = await photoToRgb565(photo);
    const response = await fetch('/app-api/couple/photo', {
      method: 'POST',
      headers: {
        'content-type': 'application/x-bibi-rgb565',
        ...(state.replyTo ? {'X-BIBI-Reply': state.replyTo} : {}),
        ...(unlock ? {'X-BIBI-Unlock': String(unlock)} : {}),
      },
      body: rgb565,
    });
    if (!response.ok) throw new Error(`Upload failed: ${response.status}`);
  } catch (error) {
    console.error(error);
    toast('Не удалось отправить фото на сервер');
    sendButton.disabled = false;
    sendButton.textContent = 'Отправить на BIBI';
    return;
  }

  if (!unlock) {
    $('#devicePhoto').src = photo;
    $('#deviceScreen').classList.add('has-photo');
  }
  closeSheet(photoSheet);
  unlockInput.value = '';
  state.replyTo = null;
  selectedMoment = undefined;
  setScreen('moments');
  toast(unlock ? 'Сюрприз ждёт своего времени' : 'Фото отправлено. Статус виден в «Моментах».');
  setTimeout(() => petEmotion('happy', 'Новый момент от вас двоих!'), 500);
  if (state.photo === photo) {
    state.photo = null;
    $('#photoInput').value = '';
    $('#photoPreview').removeAttribute('src');
    $('#photoDrop').classList.remove('loaded');
  }
  sendButton.disabled = !state.photo;
  sendButton.textContent = 'Отправить на BIBI';
});

const photoDisplay = $('#photoDisplaySeconds');
const photoDisplayStatus = $('#photoDisplayStatus');
const deviceApi = 'couple';
let savedPhotoSeconds = photoDisplay.value;

async function loadPhotoDisplay() {
  photoDisplay.disabled = true;
  try {
    const result = await accountRequest(`${deviceApi}/status`);
    savedPhotoSeconds = String(result.photoDisplaySeconds);
    photoDisplay.value = savedPhotoSeconds;
    photoDisplayStatus.textContent = 'Фото из галереи можно смотреть без таймера.';
  } catch (_) {
    photoDisplayStatus.textContent = 'Не удалось загрузить настройку. Её можно выбрать заново.';
  } finally {
    photoDisplay.disabled = false;
  }
}

photoDisplay.addEventListener('change', async () => {
  photoDisplay.disabled = true;
  photoDisplayStatus.textContent = 'Сохраняем…';
  try {
    const result = await accountRequest(`${deviceApi}/display`, { photoDisplaySeconds: Number(photoDisplay.value) });
    savedPhotoSeconds = String(result.photoDisplaySeconds);
    photoDisplayStatus.textContent = 'Сохранено. Применится к следующему фото.';
  } catch (_) {
    photoDisplay.value = savedPhotoSeconds;
    photoDisplayStatus.textContent = 'Не удалось сохранить. Попробуй ещё раз.';
  } finally {
    photoDisplay.disabled = false;
  }
});

$('#testDelivery').addEventListener('click', async () => {
  try {
    const response = await fetch('/app-api/couple/status', {
      cache: 'no-store',
    });
    const status = await response.json();
    if (!response.ok) throw new Error('status');
    if (!status.hasPhoto) {
      toast('На сервере пока нет фотографии');
      return;
    }
    toast(status.delivered === true ? 'Последнее фото доставлено на Биби' :
      status.delivered === false ? 'Последнее фото ждёт доставки' : 'Для этого фото нет отметки о доставке');
  } catch (_) {
    toast('Сервер BIBI сейчас недоступен');
    return;
  }
  const device = $('#deviceScreen');
  device.animate([
    { transform: 'scale(1)', boxShadow: '0 0 0 2px #0b0a0d' },
    { transform: 'scale(1.08)', boxShadow: '0 0 38px #ff6fae' },
    { transform: 'scale(1)', boxShadow: '0 0 0 2px #0b0a0d' },
  ], { duration: 850, easing: 'ease-in-out' });
});

const reactionLabels = { heart: '❤️ Лайк', laugh: '😂 Смех', think: '🤔 Задумчивость', angry: '😠 Злость', kiss: '😘 Поцелуй' };
const momentDate = new Intl.DateTimeFormat('ru', {dateStyle: 'medium', timeStyle: 'short'});
const momentPhoto = $('#momentPhoto');
let moments = [];
let selectedMoment;
let renderedMoment;
let momentDownload;
let momentsRequest = 0;

function dateForMoment(version) {
  return momentDate.format(Number(BigInt(version) / 1000000n));
}

async function showMoment(photo) {
  selectedMoment = photo.version;
  $('#heroMoment').hidden = false;
  $('#momentDate').textContent = dateForMoment(photo.version);
  $('#momentReaction').textContent = reactionLabels[photo.reaction] || '';
  $('#momentDelivery').textContent = photo.locked ?
    '✉️ Сюрприз откроется ' + momentDate.format(photo.unlockAt * 1000) :
    photo.delivered === null ? 'Статус доставки неизвестен' :
    photo.delivered ? 'Доставлено на Биби' : 'Ждёт доставки';
  $('#momentParent').hidden = !moments.some(item => item.version === photo.replyTo);
  $('#replyPhoto').hidden = photo.locked;
  $$('.moment-entry').forEach(button => button.setAttribute('aria-pressed', button.dataset.version === photo.version));
  if (photo.locked) {
    momentDownload?.controller.abort();
    momentDownload = null;
    momentPhoto.hidden = true;
    $('#momentStatus').textContent = '';
    return;
  }
  if (renderedMoment === photo.version) {
    momentDownload?.controller.abort();
    momentDownload = null;
    momentPhoto.hidden = false;
    $('#momentStatus').textContent = '';
    return;
  }
  if (momentDownload?.version === photo.version) return;
  momentDownload?.controller.abort();
  const controller = new AbortController();
  momentDownload = {version: photo.version, controller};
  momentPhoto.hidden = true;
  try {
    const response = await fetch(`/app-api/${deviceApi}/photo/${photo.version}`, {signal: controller.signal});
    if (!response.ok) throw new Error('photo');
    const bytes = new DataView(await response.arrayBuffer());
    if (controller.signal.aborted || selectedMoment !== photo.version) return;
    if (bytes.byteLength !== DEVICE_IMAGE_SIZE * DEVICE_IMAGE_SIZE * 2) throw new Error('size');
    const ctx = momentPhoto.getContext('2d');
    const pixels = ctx.createImageData(DEVICE_IMAGE_SIZE, DEVICE_IMAGE_SIZE);
    for (let i = 0; i < pixels.data.length; i += 4) {
      const rgb = bytes.getUint16(i / 2, true);
      pixels.data[i] = ((rgb >> 11) & 31) * 255 / 31;
      pixels.data[i + 1] = ((rgb >> 5) & 63) * 255 / 63;
      pixels.data[i + 2] = (rgb & 31) * 255 / 31;
      pixels.data[i + 3] = 255;
    }
    ctx.putImageData(pixels, 0, 0);
    renderedMoment = photo.version;
    momentPhoto.hidden = false;
    $('#momentStatus').textContent = '';
  } catch (_) {
    if (!controller.signal.aborted && selectedMoment === photo.version)
      $('#momentStatus').textContent = 'Не удалось загрузить фото.';
  } finally {
    if (momentDownload?.controller === controller) momentDownload = null;
  }
}

async function loadMoments() {
  const requestId = ++momentsRequest;
  try {
    const { photos } = await accountRequest(`${deviceApi}/moments`);
    if (requestId !== momentsRequest) return;
    const unchanged = photos.length === moments.length &&
      photos.every((photo, i) => photo.version === moments[i].version &&
        photo.reaction === moments[i].reaction && photo.locked === moments[i].locked &&
        photo.delivered === moments[i].delivered);
    moments = photos;
    if (!moments.length) {
      momentDownload?.controller.abort();
      momentDownload = null;
      $('#heroMoment').hidden = true;
      $('#momentStatus').textContent = 'Здесь появятся ваши фото и реакции.';
      $('#momentGrid').replaceChildren();
      return;
    }
    if (!unchanged) $('#momentGrid').replaceChildren(...moments.map(photo => {
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'moment-entry';
      button.dataset.version = photo.version;
      button.textContent = (photo.locked ? '✉ ' : photo.replyTo ? '↳ ' : '') + dateForMoment(photo.version) +
        (photo.reaction ? ` · ${reactionLabels[photo.reaction]}` : '');
      button.addEventListener('click', () => showMoment(photo));
      return button;
    }));
    showMoment(moments.find(photo => photo.version === selectedMoment) || moments[0]);
  } catch (_) {
    if (requestId === momentsRequest)
      $('#momentStatus').textContent = 'Не удалось загрузить моменты. Попробуем снова.';
  }
}

$('#replyPhoto').addEventListener('click', () => openPhoto(selectedMoment));
$('#momentParent').addEventListener('click', () => {
  const parent = moments.find(photo => photo.version === moments.find(item => item.version === selectedMoment)?.replyTo);
  if (parent) showMoment(parent);
});

function renderCare(care) {
  $('#dogCareStatus').textContent = care.people === 2
    ? 'Вы оба позаботились о псе. Биби радуется!'
    : `Сегодня: заботились ${care.people} из 2 · угощений ${care.feed} · игр ${care.play}`;
}

let togetherRequest = 0;
let renderedDatesKey;
function renderDates(dates) {
  const dateLabel = new Intl.DateTimeFormat('ru', {dateStyle: 'medium'});
  const key = JSON.stringify([dateLabel.format(Date.now()), dates]);
  if (key === renderedDatesKey) return;
  renderedDatesKey = key;
  $('#coupleDates').replaceChildren(...dates.map(date => {
    const row = document.createElement('li');
    const text = document.createElement('span');
    const days = Math.max(0, Math.ceil((date.starts * 1000 - Date.now()) / 86400000));
    const timing = date.starts * 1000 < Date.now() - 86400000 ? 'прошла' :
      days ? `через ${days} дн.` : 'сегодня';
    text.textContent = `${date.title} · ${dateLabel.format(date.starts * 1000)} · ${timing}`;
    const remove = document.createElement('button');
    remove.type = 'button';
    remove.className = 'text-button';
    remove.textContent = 'Удалить';
    remove.addEventListener('click', async () => {
      try { renderDates((await changeTogether({action: 'remove_date', id: date.id})).dates); }
      catch (_) { toast('Не удалось удалить дату'); }
    });
    row.append(text, remove);
    return row;
  }));
}

async function loadTogether() {
  const requestId = ++togetherRequest;
  try {
    const { care, dates } = await accountRequest(`${deviceApi}/together`);
    if (togetherRequest !== requestId) return;
    renderCare(care);
    renderDates(dates);
    const { photos } = await accountRequest(`${deviceApi}/moments`);
    if (togetherRequest !== requestId) return;
    const select = $('#datePhoto');
    const unlocked = photos.filter(photo => !photo.locked);
    if (select.options.length === unlocked.length + 1 &&
        unlocked.every((photo, i) => select.options[i + 1].value === photo.version)) return;
    const selected = select.value;
    select.replaceChildren(new Option('Без фото', ''), ...unlocked
      .map(photo => new Option(dateForMoment(photo.version), photo.version)));
    if ([...select.options].some(option => option.value === selected)) select.value = selected;
  } catch (_) {
    if (togetherRequest === requestId)
      $('#dogCareStatus').textContent = 'Не удалось обновить состояние питомца';
  }
}

async function changeTogether(data) {
  const response = await accountRequest(`${deviceApi}/together`, data);
  ++togetherRequest;
  return response;
}

$$('[data-care], #thinkingOfYou').forEach(button => button.addEventListener('click', async () => {
  const action = button.dataset.care || 'heart';
  button.disabled = true;
  try {
    const response = await changeTogether({action});
    if (response.care) {
      renderCare(response.care);
      petEmotion('happy', action === 'feed' ? 'Спасибо за угощение!' : 'Поиграем ещё?');
    } else {
      toast('Сердечко отправлено на Биби');
    }
  } catch (_) {
    toast('Не удалось отправить. Попробуй ещё раз.');
  } finally {
    button.disabled = false;
  }
}));

$('#dateForm').addEventListener('submit', async event => {
  event.preventDefault();
  const form = event.currentTarget;
  const starts = Math.floor(new Date($('#dateWhen').value + 'T00:00:00').getTime() / 1000);
  const button = $('button', form);
  button.disabled = true;
  try {
    const response = await changeTogether({
      action: 'date', title: $('#dateTitle').value, starts, photo: $('#datePhoto').value,
    });
    renderDates(response.dates);
    form.reset();
  } catch (_) {
    toast('Не удалось сохранить дату. Проверь день и название.');
  } finally {
    button.disabled = false;
  }
});

async function updateConnection() {
  try {
    const { online } = await accountRequest(`${deviceApi}/status`);
    $('#deviceConnection').textContent = online ? 'На связи' : 'Нет связи';
    $('#deviceConnection').classList.toggle('offline', !online);
  } catch (_) {
    $('#deviceConnection').textContent = 'Статус неизвестен';
  }
}

async function openPartnerInvite() {
  openSheet(inviteSheet);
  try {
    const { name } = await accountRequest(`${deviceApi}/partner`);
    if (name) {
      $('#inviteStatus').textContent = `Партнёр подключён: ${name}. Реакции доступны вам обоим в «Моментах».`;
      $('#inviteLink').hidden = true;
      $('#copyCode').hidden = true;
    }
  } catch (_) {
    $('#inviteStatus').textContent = 'Не удалось проверить приглашение. Попробуй ещё раз.';
  }
}

$('#copyCode').addEventListener('click', async () => {
  const button = $('#copyCode');
  const link = $('#inviteLink');
  if (!link.value) {
    button.disabled = true;
    try {
      const result = await accountRequest('invite', {});
      link.value = location.origin + '/#invite=' + result.token;
      link.hidden = false;
      button.textContent = 'Скопировать ссылку';
      $('#inviteStatus').textContent = 'Отправь ссылку партнёру. Она действует 24 часа.';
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
    $('#inviteStatus').textContent = 'Скопируй выделенную ссылку и отправь партнёру.';
  }
});

$('#profileButton').addEventListener('click', () => {
  toast(authenticatedName || 'Войди в аккаунт БИБИ');
});

// Eyes follow the pointer inside the pet card, giving the product its living quality.
$('#petCard').addEventListener('pointermove', event => {
  const rect = event.currentTarget.getBoundingClientRect();
  const x = Math.max(-9, Math.min(9, (event.clientX - rect.left - rect.width / 2) / 13));
  const y = Math.max(-8, Math.min(8, (event.clientY - rect.top - rect.height / 2) / 13));
  $$('.pupil').forEach(pupil => pupil.style.transform = `translate(${x}px, ${y}px)`);
});
$('#petCard').addEventListener('pointerleave', () => $$('.pupil').forEach(pupil => pupil.style.transform = ''));

const registration = $('#registration');
const workspace = $('.workspace');
let authenticatedName = '';
let canManageDevice = false;
let canInvite = false;
let accountMode = 'register';
let pendingPair = /^#pair=([A-Z2-9]{8})$/i.exec(location.hash)?.[1] || '';
let pendingInvite = /^#invite=([A-Za-z0-9_-]{32})$/.exec(location.hash)?.[1] || '';
const errorMessages = {
  invalid_fields: 'Проверь имя и почту. В пароле должно быть не меньше 10 символов.',
  account_exists: 'Аккаунт с такой почтой уже есть. Войди с паролем.',
  wrong_credentials: 'Почта или пароль не совпали.',
  invalid_pair_code: 'Код неверный или уже истёк. Возьми новый код с экрана БИБИ.',
  device_claimed: 'Этот БИБИ уже привязан к другому аккаунту.',
  too_many_devices: 'У вашей пары уже два брелока. Отвяжи один, чтобы добавить новый.',
  already_paired: 'Ты уже состоишь в паре. Сначала выйди из неё.',
  try_later: 'Слишком много попыток. Попробуй чуть позже.',
  login_required: 'Войди в аккаунт и повтори привязку.',
  invalid_invite: 'Ссылка истекла или уже использована. Попроси партнёра создать новую.',
  own_invite: 'Отправь ссылку партнёру, чтобы он открыл её со своего аккаунта.',
  partner_linked: 'У этого БИБИ уже есть партнёр.',
};

function showRegistrationStep(step) {
  workspace.inert = true;
  registration.classList.add('open');
  registration.setAttribute('aria-hidden', 'false');
  $$('.registration-step').forEach(item => {
    item.classList.toggle('active', item.dataset.registerStep === step);
  });
}

function showAccount(mode) {
  accountMode = mode;
  const creating = mode === 'register';
  $('#nameField').hidden = !creating;
  $('#registerName').required = creating;
  $('#registerPassword').autocomplete = creating ? 'new-password' : 'current-password';
  $('#accountTitle').textContent = pendingInvite ? 'Приглашение в пару' : pendingPair ? 'Привяжи своего БИБИ' :
    creating ? 'Создай аккаунт' : 'Вход в БИБИ';
  $('#accountSubmit').textContent = pendingInvite ? (creating ? 'Создать аккаунт и принять' : 'Войти и принять') : creating ?
    (pendingPair ? 'Создать аккаунт и привязать' : 'Создать аккаунт') :
    (pendingPair ? 'Войти и привязать' : 'Войти');
  $('#switchAccountMode').textContent = creating ? 'Уже есть аккаунт? Войти' : 'Создать аккаунт';
  $('#accountError').textContent = '';
  showRegistrationStep('account');
}

function openBibi() {
  registration.classList.remove('open');
  registration.setAttribute('aria-hidden', 'true');
  workspace.inert = false;
  $('#inviteButton').hidden = !canInvite;
  $('#wifiSetupButton').hidden = !canManageDevice;
  $('#photoDisplaySetting').hidden = !canManageDevice;
  $('#profileButton').textContent = authenticatedName.slice(0, 1).toUpperCase() || 'Б';
  setScreen('device');
  if (canManageDevice) loadPhotoDisplay();
}

async function accountRequest(path, data) {
  const response = await fetch('/app-api/' + path, data === undefined ?
    { cache: 'no-store' } :
    { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(data) });
  if (response.status === 429) throw new Error('try_later');
  const payload = await response.json();
  if (!response.ok) throw new Error(payload.error);
  return payload;
}

function useSession(session) {
  authenticatedName = session.name || '';
  canManageDevice = !!session.canManageDevice;
  canInvite = !!session.canInvite;
  if (session.paired) {
    if (pendingPair || pendingInvite) history.replaceState(null, '', location.pathname + location.search);
    pendingPair = pendingInvite = '';
    openBibi();
    return;
  }
  if (session.name) {
    if (pendingInvite) {
      showRegistrationStep('invite');
      return;
    }
    if (pendingPair) $('#deviceCode').value = pendingPair;
    showRegistrationStep('pair');
    return;
  }
  if (pendingPair || pendingInvite) showAccount('register');
  else showRegistrationStep('welcome');
}

async function linkDevice(code) {
  const session = await accountRequest('pair', { code });
  authenticatedName = session.name;
  canManageDevice = !!session.canManageDevice;
  canInvite = !!session.canInvite;
  pendingPair = '';
  history.replaceState(null, '', location.pathname + location.search);
  showRegistrationStep('success');
}

async function joinInvite() {
  const session = await accountRequest('join', { token: pendingInvite });
  useSession(session);
  setScreen('moments');
}

async function runForm(form, errorNode, submit) {
  const button = $('button', form);
  button.disabled = true;
  errorNode.textContent = '';
  try {
    await submit();
  } catch (error) {
    errorNode.textContent = errorMessages[error.message] || 'Сервер БИБИ недоступен. Попробуй ещё раз.';
  } finally {
    button.disabled = false;
  }
}

$('#startRegistration').addEventListener('click', () => showAccount('register'));
$('#existingAccount').addEventListener('click', () => showAccount('login'));
$('#switchAccountMode').addEventListener('click', () => showAccount(accountMode === 'register' ? 'login' : 'register'));
$('#accountBack').addEventListener('click', () => showRegistrationStep('welcome'));
$('#accountForm').addEventListener('submit', event => {
  event.preventDefault();
  const form = event.currentTarget;
  runForm(form, $('#accountError'), async () => {
    const session = await accountRequest(accountMode, {
      name: $('#registerName').value.trim(),
      email: $('#registerEmail').value.trim(),
      password: $('#registerPassword').value,
    });
    $('#registerPassword').value = '';
    if (pendingInvite && !session.paired) {
      try {
        await joinInvite();
      } catch (error) {
        useSession(session);
        $('#joinError').textContent = errorMessages[error.message] || 'Не удалось принять приглашение.';
      }
      return;
    }
    if (pendingPair && !session.paired) {
      try {
        await linkDevice(pendingPair);
      } catch (error) {
        if (error.message === 'invalid_pair_code') {
          pendingPair = '';
          $('#deviceCode').value = '';
          history.replaceState(null, '', location.pathname + location.search);
        }
        useSession(session);
        $('#codeError').textContent = errorMessages[error.message] || 'Не удалось привязать БИБИ. Попробуй ещё раз.';
      }
      return;
    }
    useSession(session);
  });
});
$('#pairForm').addEventListener('submit', event => {
  event.preventDefault();
  const form = event.currentTarget;
  runForm(form, $('#codeError'), async () => {
    await linkDevice($('#deviceCode').value);
  });
});
$('#joinForm').addEventListener('submit', event => {
  event.preventDefault();
  runForm(event.currentTarget, $('#joinError'), joinInvite);
});
$('#finishRegistration').addEventListener('click', openBibi);
async function signOut() {
  try {
    await accountRequest('logout', {});
    location.reload();
  } catch (_) {
    toast('Не удалось выйти. Попробуй ещё раз.');
  }
}
$('#pairLogout').addEventListener('click', signOut);
$('#inviteLogout').addEventListener('click', signOut);
$('#signOutButton').addEventListener('click', signOut);
$('#restartDemo').addEventListener('click', signOut);
accountRequest('session').then(useSession).catch(() => showRegistrationStep('welcome'));

async function checkDeviceLink() {
  if (workspace.inert || document.hidden) return;
  try {
    const session = await accountRequest('session');
    if (!session.paired && !workspace.inert) location.reload();
  } catch (_) {
    // A brief network outage does not change the current link.
  }
}
document.addEventListener('visibilitychange', checkDeviceLink);
setInterval(checkDeviceLink, 15000);
setInterval(() => {
  if (workspace.inert || document.hidden) return;
  const screen = $('.screen.active').dataset.screen;
  if (screen === 'moments') loadMoments();
  if (screen === 'home') loadTogether();
  if (screen === 'device') updateConnection();
}, 5000);
