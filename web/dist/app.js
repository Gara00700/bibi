const $ = (selector, root = document) => root.querySelector(selector);
const $$ = (selector, root = document) => [...root.querySelectorAll(selector)];

const state = {
  mood: 78,
  energy: 64,
  bond: 12,
  photo: null,
  goals: 1,
};

const DEVICE_CODE = 'BIBI-7K2P9';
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
}

$$('[data-tab]').forEach(button => button.addEventListener('click', () => setScreen(button.dataset.tab)));

function updateStats() {
  $('#moodValue').textContent = `${state.mood}%`;
  $('#energyValue').textContent = `${state.energy}%`;
  $('#bondValue').textContent = state.bond;
  $('#moodBar').style.width = `${state.mood}%`;
  $('#energyBar').style.width = `${state.energy}%`;
  $('#bondBar').style.width = `${Math.min(100, state.bond * 4.4)}%`;
  $('#goalCount').textContent = `${state.goals}/3`;
}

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

$$('[data-care]').forEach(button => button.addEventListener('click', () => {
  const type = button.dataset.care;
  if (type === 'feed') {
    state.mood = Math.min(100, state.mood + 6);
    state.energy = Math.min(100, state.energy + 8);
    state.bond += 1;
    petEmotion('happy', 'Ммм! Вы оба меня балуете 🍓');
    toast('Биби сыт и доволен');
  } else {
    state.mood = Math.min(100, state.mood + 9);
    state.energy = Math.max(0, state.energy - 4);
    state.bond += 2;
    petEmotion('excited', 'Ещё! Ещё! 🎈');
    toast('Близость +2');
    const goal = $('#goalCare');
    if (!goal.classList.contains('completed')) {
      goal.classList.add('completed');
      state.goals = Math.min(3, state.goals + 1);
    }
  }
  updateStats();
}));

const photoSheet = $('#photoSheet');
const inviteSheet = $('#inviteSheet');
const wifiSheet = $('#wifiSheet');
function openSheet(sheet) { sheet.classList.add('open'); sheet.setAttribute('aria-hidden', 'false'); }
function closeSheet(sheet) { sheet.classList.remove('open'); sheet.setAttribute('aria-hidden', 'true'); }
['#openCamera', '#momentsAdd', '#goalPhoto'].forEach(selector => $(selector).addEventListener('click', () => openSheet(photoSheet)));
$('#inviteButton').addEventListener('click', () => openSheet(inviteSheet));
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
    showBleState('BIBI не найден', 'Убедись, что устройство включено и находится рядом');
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
    await bibiBle.ssid.writeValueWithResponse(encoder.encode(ssid));
    await bibiBle.password.writeValueWithResponse(encoder.encode(password));
    await bibiBle.command.writeValueWithResponse(Uint8Array.of(1));
    showBleState('Настройки переданы', 'BIBI подключается к Wi‑Fi…', true);
    await new Promise(resolve => setTimeout(resolve, 4500));
    const value = await bibiBle.status.readValue();
    const status = new TextDecoder().decode(value.buffer);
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
  const file = event.target.files[0];
  if (!file) return;
  const reader = new FileReader();
  reader.addEventListener('load', () => {
    state.photo = reader.result;
    $('#photoPreview').src = state.photo;
    $('#photoDrop').classList.add('loaded');
    $('#sendPhoto').disabled = false;
  });
  reader.readAsDataURL(file);
});

$('#sendPhoto').addEventListener('click', async () => {
  const photo = state.photo;
  if (!photo) return;
  const sendButton = $('#sendPhoto');
  sendButton.disabled = true;
  sendButton.textContent = 'Отправляем на BIBI…';

  try {
    const rgb565 = await photoToRgb565(photo);
    const response = await fetch(`/app-api/devices/${DEVICE_CODE}/photo`, {
      method: 'POST',
      headers: {
        'content-type': 'application/x-bibi-rgb565',
        'x-bibi-width': String(DEVICE_IMAGE_SIZE),
        'x-bibi-height': String(DEVICE_IMAGE_SIZE),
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

  const device = $('#deviceScreen');
  $('#devicePhoto').src = photo;
  device.classList.add('has-photo');
  const hero = $('#heroMoment .placeholder-photo');
  hero.style.background = `center/cover url("${photo}")`;
  hero.innerHTML = '';
  state.mood = Math.min(100, state.mood + 12);
  state.bond += 3;
  const goal = $('#goalPhoto');
  if (!goal.classList.contains('completed')) {
    goal.classList.add('completed');
    state.goals = Math.min(3, state.goals + 1);
  }
  updateStats();
  closeSheet(photoSheet);
  setScreen('device');
  toast('Фото сохранено на сервере для BIBI ❤');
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
const deviceApi = `devices/${DEVICE_CODE}`;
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
    const response = await fetch(`/app-api/devices/${DEVICE_CODE}/status`, {
      cache: 'no-store',
    });
    const status = await response.json();
    if (!response.ok || !status.hasPhoto) {
      toast('На сервере пока нет фотографии');
      return;
    }
    toast(`Фото готово для BIBI · ${Math.round(status.bytes / 1024)} КиБ`);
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

$('.heart-button').addEventListener('click', event => {
  const counter = $('span', event.currentTarget);
  counter.textContent = Number(counter.textContent) + 1;
  event.currentTarget.animate([{ transform: 'scale(1)' }, { transform: 'scale(1.25)' }, { transform: 'scale(1)' }], { duration: 350 });
  toast('Лера увидит твою реакцию');
});

$('#copyCode').addEventListener('click', async () => {
  try { await navigator.clipboard.writeText('BIBI-LOVE-927'); } catch (_) {}
  toast('Код скопирован');
  closeSheet(inviteSheet);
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
let accountMode = 'register';
let pendingPair = /^#pair=([A-Z2-9]{8})$/i.exec(location.hash)?.[1] || '';
const errorMessages = {
  invalid_fields: 'Проверь имя и почту. В пароле должно быть не меньше 10 символов.',
  account_exists: 'Аккаунт с такой почтой уже есть. Войди с паролем.',
  wrong_credentials: 'Почта или пароль не совпали.',
  invalid_pair_code: 'Код неверный или уже истёк. Возьми новый код с экрана БИБИ.',
  device_claimed: 'Этот БИБИ уже привязан к другому аккаунту.',
  try_later: 'Слишком много попыток. Попробуй чуть позже.',
  login_required: 'Войди в аккаунт и повтори привязку.',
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
  $('#accountTitle').textContent = pendingPair ? 'Привяжи своего БИБИ' :
    creating ? 'Создай аккаунт' : 'Вход в БИБИ';
  $('#accountSubmit').textContent = creating ?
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
  $('#profileButton').textContent = authenticatedName.slice(0, 1).toUpperCase() || 'Б';
  setScreen('device');
  loadPhotoDisplay();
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
  if (session.paired) {
    if (pendingPair) history.replaceState(null, '', location.pathname + location.search);
    openBibi();
    return;
  }
  if (session.name) {
    if (pendingPair) $('#deviceCode').value = pendingPair;
    showRegistrationStep('pair');
    return;
  }
  if (pendingPair) showAccount('register');
  else showRegistrationStep('welcome');
}

async function linkDevice(code) {
  const session = await accountRequest('pair', { code });
  authenticatedName = session.name;
  pendingPair = '';
  history.replaceState(null, '', location.pathname + location.search);
  showRegistrationStep('success');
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

updateStats();
