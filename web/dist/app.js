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
  if (!state.photo) return;
  const sendButton = $('#sendPhoto');
  sendButton.disabled = true;
  sendButton.textContent = 'Отправляем на BIBI…';

  try {
    const rgb565 = await photoToRgb565(state.photo);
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
  $('#devicePhoto').src = state.photo;
  device.classList.add('has-photo');
  const hero = $('#heroMoment .placeholder-photo');
  hero.style.background = `center/cover url("${state.photo}")`;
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
  sendButton.disabled = false;
  sendButton.textContent = 'Отправить на BIBI';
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
  const profile = JSON.parse(localStorage.getItem('bibi-profile') || '{}');
  toast(`Профиль ${profile.name || 'Игоря'} · BIBI на связи`);
});

// Eyes follow the pointer inside the pet card, giving the product its living quality.
$('#petCard').addEventListener('pointermove', event => {
  const rect = event.currentTarget.getBoundingClientRect();
  const x = Math.max(-9, Math.min(9, (event.clientX - rect.left - rect.width / 2) / 13));
  const y = Math.max(-8, Math.min(8, (event.clientY - rect.top - rect.height / 2) / 13));
  $$('.pupil').forEach(pupil => pupil.style.transform = `translate(${x}px, ${y}px)`);
});
$('#petCard').addEventListener('pointerleave', () => $$('.pupil').forEach(pupil => pupil.style.transform = ''));

const onboarding = $('#onboarding');
const onboardingContent = [
  {
    title: 'Питомец, которого вы растите вместе',
    text: 'Ваши касания, фотографии и забота постепенно создают его характер.',
    background: 'linear-gradient(145deg, #7d65ef, #ff8eb9)',
  },
  {
    title: 'Привяжи BIBI за пару минут',
    text: 'Приложение найдёт устройство по Bluetooth, подключит его к Wi‑Fi и сохранит в твоём аккаунте.',
    background: 'linear-gradient(145deg, #4d9fe8, #6a5ce7)',
  },
  {
    title: 'Пригласи своего человека',
    text: 'Один код свяжет ваши устройства. С этого момента вы вместе заботитесь об одном Биби.',
    background: 'linear-gradient(145deg, #ff7ba6, #f4a559)',
  },
];
let onboardIndex = 0;
function renderOnboarding() {
  const content = onboardingContent[onboardIndex];
  $('#onboardStep').textContent = `Шаг ${onboardIndex + 1} из 3`;
  $('#onboardTitle').textContent = content.title;
  $('#onboardText').textContent = content.text;
  $('#onboardArt').style.background = content.background;
  $$('.onboard-dots i').forEach((dot, index) => dot.classList.toggle('active', index === onboardIndex));
  $('#nextOnboarding').textContent = onboardIndex === 2 ? 'Открыть BIBI' : 'Продолжить';
}
function closeOnboarding() {
  onboarding.classList.remove('open');
  onboarding.setAttribute('aria-hidden', 'true');
  localStorage.setItem('bibi-onboarding', 'seen');
}
$('#nextOnboarding').addEventListener('click', () => {
  if (onboardIndex < 2) { onboardIndex += 1; renderOnboarding(); }
  else closeOnboarding();
});
$('#skipOnboarding').addEventListener('click', closeOnboarding);
// Registration and QR pairing flow. BarcodeDetector is used when the browser
// supports it; manual entry remains available for iOS versions without it.
const registration = $('#registration');
const registerSteps = ['welcome', 'scan', 'profile', 'success'];
let registerStep = 'welcome';
let scannerStream = null;
let scannerTimer = null;

function showRegistrationStep(name) {
  registerStep = name;
  $$('.registration-step').forEach(step => step.classList.toggle('active', step.dataset.registerStep === name));
  $$('.registration-progress i').forEach((dot, index) => dot.classList.toggle('active', index <= registerSteps.indexOf(name)));
  if (name !== 'scan') stopScanner();
}

function openRegistration(step = 'welcome') {
  onboarding.classList.remove('open');
  registration.classList.add('open');
  registration.setAttribute('aria-hidden', 'false');
  showRegistrationStep(step);
}

function closeRegistration() {
  stopScanner();
  registration.classList.remove('open');
  registration.setAttribute('aria-hidden', 'true');
}

function stopScanner() {
  window.clearTimeout(scannerTimer);
  scannerTimer = null;
  if (scannerStream) scannerStream.getTracks().forEach(track => track.stop());
  scannerStream = null;
  const video = $('#scannerVideo');
  video.srcObject = null;
  $('#scanner').classList.remove('camera-on');
}

function acceptDeviceCode(value = 'BIBI-7K2P9') {
  const normalized = String(value).trim().toUpperCase();
  const code = normalized.startsWith('BIBI://')
    ? (normalized.match(/(?:CODE=|PAIR\/)([A-Z0-9-]+)/)?.[1] || '7K2P9')
    : normalized.replace(/[^A-Z0-9-]/g, '');
  if (!/^BIBI-[A-Z0-9]{5,8}$/.test(code) && !/^[A-Z0-9]{5,8}$/.test(code)) return false;
  localStorage.setItem('bibi-device-code', code.startsWith('BIBI-') ? code : `BIBI-${code}`);
  $('#scanner').classList.add('found');
  if (navigator.vibrate) navigator.vibrate([40, 30, 80]);
  stopScanner();
  setTimeout(() => showRegistrationStep('profile'), 800);
  return true;
}

async function scanFrame(detector) {
  if (!scannerStream || registerStep !== 'scan') return;
  try {
    const codes = await detector.detect($('#scannerVideo'));
    if (codes.length && acceptDeviceCode(codes[0].rawValue)) return;
  } catch (_) {}
  scannerTimer = window.setTimeout(() => scanFrame(detector), 260);
}

async function startScanner() {
  if (!navigator.mediaDevices?.getUserMedia) {
    $('#manualCode').classList.add('open');
    toast('Камера недоступна — введи код вручную');
    return;
  }
  try {
    scannerStream = await navigator.mediaDevices.getUserMedia({ video: { facingMode: { ideal: 'environment' } }, audio: false });
    const video = $('#scannerVideo');
    video.srcObject = scannerStream;
    await video.play();
    $('#scanner').classList.add('camera-on');
    $('#startScanner').textContent = 'Камера включена';
    if ('BarcodeDetector' in window) {
      const formats = await BarcodeDetector.getSupportedFormats();
      const detector = new BarcodeDetector({ formats: formats.includes('qr_code') ? ['qr_code'] : formats });
      scanFrame(detector);
    } else {
      $('#manualCode').classList.add('open');
      toast('Наведи камеру или введи код под QR');
    }
  } catch (_) {
    $('#manualCode').classList.add('open');
    toast('Нет доступа к камере — используй код под QR');
  }
}

$('#startRegistration').addEventListener('click', () => showRegistrationStep('scan'));
$('#existingAccount').addEventListener('click', () => {
  toast('Сначала привяжем BIBI к существующему аккаунту');
  showRegistrationStep('scan');
});
$('#startScanner').addEventListener('click', startScanner);
$('#demoScan').addEventListener('click', () => {
  $('#scanner').classList.add('camera-on');
  setTimeout(() => acceptDeviceCode('BIBI-7K2P9'), 500);
});
$('#manualToggle').addEventListener('click', () => $('#manualCode').classList.toggle('open'));
$('#manualCode').addEventListener('submit', event => {
  event.preventDefault();
  const valid = acceptDeviceCode($('#deviceCode').value);
  $('#codeError').textContent = valid ? '' : 'Проверь код: он начинается с BIBI‑ и содержит 5–8 символов.';
});
$$('[data-register-back]').forEach(button => button.addEventListener('click', () => {
  showRegistrationStep(registerStep === 'profile' ? 'scan' : 'welcome');
}));
$('#profileForm').addEventListener('submit', event => {
  event.preventDefault();
  const name = $('#registerName').value.trim();
  const email = $('#registerEmail').value.trim();
  if (!name || !email || !$('#registerConsent').checked) return;
  localStorage.setItem('bibi-profile', JSON.stringify({ name, email, device: localStorage.getItem('bibi-device-code') }));
  localStorage.setItem('bibi-registered', 'yes');
  $('#profileButton').textContent = name.slice(0, 1).toUpperCase();
  showRegistrationStep('success');
});
$('#finishRegistration').addEventListener('click', () => {
  localStorage.setItem('bibi-onboarding', 'seen');
  closeRegistration();
  setScreen('device');
  toast('BIBI подключён к твоему аккаунту');
});
$('#pairDeviceButton').addEventListener('click', () => openRegistration('scan'));
$('#restartDemo').addEventListener('click', () => openRegistration('welcome'));

const savedProfile = JSON.parse(localStorage.getItem('bibi-profile') || '{}');
if (savedProfile.name) $('#profileButton').textContent = savedProfile.name.slice(0, 1).toUpperCase();
if (!localStorage.getItem('bibi-registered')) openRegistration('welcome');

updateStats();
