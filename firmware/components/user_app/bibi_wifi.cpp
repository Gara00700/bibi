#include "bibi_wifi.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include <cstdlib>
#include <ctime>
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "photo_sync.h"
#include "lwip/sockets.h"

namespace {
constexpr char tag[] = "BIBI_WIFI";
constexpr char setup_ssid[] = "BIBI-Setup";
constexpr char portal_url[] = "http://192.168.4.1/";
constexpr TickType_t attempt_timeout = pdMS_TO_TICKS(12000);
constexpr TickType_t hotspot_check_every = pdMS_TO_TICKS(2 * 60 * 1000);  // while on the home network
constexpr TickType_t no_internet_pause = pdMS_TO_TICKS(10 * 60 * 1000);   // a network without internet waits
constexpr int8_t hotspot_min_rssi = -80;                                  // switch only to a usable hotspot

struct Profile {
    char ssid[33];
    char password[65];
};

Profile profiles[2] = {};
// The role of each saved network, under state_lock. A role the person chose
// stays; the others are guessed from the access point.
enum Role : int8_t { unknown, hotspot, home, guessed_hotspot };
int8_t roles[2] = {unknown, unknown};
WifiKind candidate_kind = WifiKind::automatic;
WifiKind trial_kind = WifiKind::automatic;
int current_slot = -1;  // the network BIBI is on, -1 none
SemaphoreHandle_t state_lock;
char status_text[80] = "not-configured";
char setup_password[9] = {};
std::atomic_bool online{false};
std::atomic_bool setup_requested{false};
std::atomic_bool try_next{false};
std::atomic_uint revision{0};
std::atomic<BibiWifiSetup> setup_state{BibiWifiSetup::waiting};
std::atomic_bool phone_joined{false};
Profile candidate = {};
int candidate_slot = -1;
bool candidate_queued = false;
char setup_network[33] = {};
esp_netif_t *ap_netif;
struct ifreq ap_interface = {};

void set_status(const char *state, const char *ssid = "") {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::snprintf(status_text, sizeof(status_text), "%s:%s", state, ssid);
    xSemaphoreGive(state_lock);
}

void wifi_event(void *, esp_event_base_t base, int32_t id, void *) {
    if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_DISCONNECTED || id == WIFI_EVENT_STA_STOP)) {
        online = false;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        online = true;
    } else if (base == IP_EVENT && id == IP_EVENT_ASSIGNED_IP_TO_CLIENT) {
        ESP_LOGI(tag, "Setup network assigned an address to the phone");
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        phone_joined = true;
        ESP_LOGI(tag, "Phone joined the setup access point");
    } else if (base == WIFI_EVENT && (id == WIFI_EVENT_AP_STADISCONNECTED || id == WIFI_EVENT_AP_STOP)) {
        phone_joined = false;
    }
}

void load_profiles() {
    nvs_handle_t handle;
    if (nvs_open("bibi_wifi", NVS_READONLY, &handle) != ESP_OK) return;
    size_t size = sizeof(profiles);
    if (nvs_get_blob(handle, "profiles_v1", profiles, &size) != ESP_OK || size != sizeof(profiles)) {
        std::memset(profiles, 0, sizeof(profiles));
        size_t ssid_size = sizeof(profiles[0].ssid);
        size_t password_size = sizeof(profiles[0].password);
        if (nvs_get_str(handle, "ssid", profiles[0].ssid, &ssid_size) != ESP_OK ||
            nvs_get_str(handle, "password", profiles[0].password, &password_size) != ESP_OK) {
            profiles[0] = {};
        }
    }
    size_t roles_size = sizeof(roles);
    if (nvs_get_blob(handle, "roles", roles, &roles_size) != ESP_OK || roles_size != sizeof(roles))
        roles[0] = roles[1] = unknown;
    for (auto &role : roles)
        if (role < unknown || role > guessed_hotspot) role = unknown;
    nvs_close(handle);
    for (auto &profile : profiles) {
        profile.ssid[32] = '\0';
        profile.password[64] = '\0';
    }
}

constexpr char page[] = R"HTML(<!doctype html><html lang="ru"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>БИБИ · Wi-Fi</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#211932;color:#fff4ea;font:16px system-ui,sans-serif}
main{max-width:27rem;margin:auto;padding:20px 18px 26px}
header{display:flex;align-items:center;justify-content:space-between;font-size:13px;font-weight:700;letter-spacing:1px;color:#ffaf85}
header i{display:inline-block;width:8px;height:8px;border-radius:5px;background:#945e63;margin-left:5px}
header i:nth-child(2){width:24px;background:#ff8a5b}
section{display:flex;align-items:center;gap:12px;margin:20px 0}
img{width:26%;height:auto;image-rendering:pixelated;border-radius:50%}
section p{position:relative;background:#fff0d6;color:#361f37;border-radius:15px;padding:12px 14px;line-height:1.35;margin:0}
section p:before{content:"";position:absolute;left:-7px;top:44%;border:8px solid transparent;border-left:0;border-right-color:#fff0d6}
b{display:block;color:#9e3b41;margin-bottom:3px}
h1{font-size:24px;line-height:1.2;margin:0 0 18px}
label,summary{display:block;font-weight:600;font-size:15px}
input,select,button{display:block;width:100%;min-width:0;font:inherit;padding:12px;margin:6px 0 12px;border:1px solid #695779;border-radius:12px;background:#34294b;color:#fff4ea}
button{background:#ff986e;color:#321b29;font-weight:750;border:0;cursor:pointer}button:disabled{opacity:.62}
.secondary{background:transparent;color:#ffe1ce;padding:6px}
details{margin-bottom:16px}summary{cursor:pointer;color:#ffbb98;font-weight:500}
.check{display:flex;align-items:center;gap:8px;margin-bottom:16px;font-weight:400}
input[type=checkbox]{width:18px;height:18px;accent-color:#ff986e;margin:0}
#status{font-size:15px;line-height:1.5;color:#ffdec3;margin:10px 0;text-align:center}
@media(max-width:350px){main{padding:14px}section{font-size:14px}h1{font-size:21px}}
</style>
<main><header>БИБИ <span aria-label="Шаг 2"><i></i><i></i><i></i></span></header>
<section><img alt="Софа и Игорь" src="data:image/webp;base64,)HTML"
#include "setup_heroes.inc"
R"HTML("><p><b>Игорь</b><span id="line">Мы на связи! Выбери сеть, к которой подключим наш дом.</span></p></section>
<h1>Wi-Fi для Биби</h1>
<form id="setup" method="post" action="/save">
<label for="networks">Сети 2,4 ГГц</label><select id="networks"><option value="">Ищем сети…</option></select>
<details id="manual"><summary>Ввести название вручную</summary>
<label>Название Wi-Fi<input name="ssid" maxlength="32" autocomplete="off" autocapitalize="none" spellcheck="false"></label></details>
<label>Пароль Wi-Fi<input name="password" type="password" maxlength="64" autocomplete="new-password"></label>
<label class="check"><input id="showPassword" type="checkbox">Показать пароль</label>
<label for="kind">Что это за сеть</label><select name="kind" id="kind">
<option value="auto">Пусть БИБИ определит сам</option><option value="hotspot">Точка доступа телефона</option><option value="home">Домашний Wi-Fi</option>
</select>
<button id="connect">Подключить Биби</button><button id="refresh" class="secondary" type="button">Обновить список сетей</button>
</form><p id="status" role="status">Окно закрылось? Следующий шаг появится на Биби.</p></main>
<script>
const form=document.querySelector('#setup'), list=document.querySelector('#networks');
const statusText=document.querySelector('#status'), connect=document.querySelector('#connect'), refresh=document.querySelector('#refresh');
const messages={connecting:'БИБИ подключается к сети…',connected:'Верни телефон в интернет. Если на Биби появился новый QR, отсканируй его и войди в аккаунт.',
bad_network:'Подключиться не получилось. Проверь пароль и выбери сеть 2,4 ГГц.',
save_failed:'Не удалось сохранить сеть. Попробуй ещё раз.'};
let applying=false, timer;
function show(state){
 if(messages[state])statusText.textContent=messages[state];
 applying=state==='connecting';
 connect.disabled=applying||state==='connected'; refresh.disabled=connect.disabled;
 if(applying)timer=setTimeout(poll,950);
 if(state==='connected'){
   form.elements.password.value=''; form.hidden=true;
   document.querySelector('#line').textContent='Получилось! Наш дом в сети.';
   document.querySelector('h1').textContent='Wi-Fi подключён';
 }
 if(state==='connecting')statusText.scrollIntoView({block:'nearest'});
}
async function poll(){
 try{const response=await fetch('/status',{cache:'no-store'});show(await response.text());}
 catch(_){if(applying){statusText.textContent='Подключение проверяется. Следи за экраном БИБИ.';timer=setTimeout(poll,1400);}}
}
async function scan(){
 refresh.disabled=true; list.replaceChildren(new Option('Ищем сети…',''));
 try{const response=await fetch('/networks',{cache:'no-store'});if(!response.ok)throw Error();
   const networks=await response.json(); list.replaceChildren(new Option('Выбери сеть',''));
   networks.forEach(name=>list.add(new Option(name,name)));
   if(!networks.length)list.options[0].text='Сети не найдены';
 }catch(_){list.options[0].text='Введи имя сети вручную';}
 finally{refresh.disabled=applying;}
}
list.onchange=()=>{if(list.value){form.elements.ssid.value=list.value;document.querySelector('#manual').open=false;}};
refresh.onclick=()=>{form.elements.ssid.value='';scan();};
form.elements.ssid.oninput=()=>{list.value='';};
document.querySelector('#showPassword').onchange=event=>{
 form.elements.password.type=event.target.checked?'text':'password';
};
form.onsubmit=async event=>{
 event.preventDefault();
 if(!form.elements.ssid.value){statusText.textContent='Выбери сеть или введи её название.';list.focus();return;}
 clearTimeout(timer);show('connecting');clearTimeout(timer);
 try{
  const response=await fetch('/save',{method:'POST',body:new URLSearchParams(new FormData(form))});
  if(response.status===409){
    applying=false; connect.disabled=refresh.disabled=false; document.querySelector('#kind').focus();
    statusText.textContent='Обе сети уже сохранены. Выбери, что это за сеть: её и заменим.'; return;
  }
  if(response.status===503){timer=setTimeout(poll,950);return;}
  if(!response.ok){
    const error=await response.text();
    applying=false;connect.disabled=refresh.disabled=false;
    statusText.textContent=error==='invalid_password'
      ?'Пароль Wi-Fi должен быть от 8 до 63 символов или 64 шестнадцатеричных знака.'
      :error==='invalid_ssid'?'Проверь название сети или выбери её из списка.'
      :'Не удалось отправить настройки. Обнови страницу и попробуй снова.';
    return;
  }
 }catch(_){statusText.textContent='Следи за экраном БИБИ. Если проверка не началась, подключись к BIBI-Setup повторно.';}
 timer=setTimeout(poll,950);
};
scan();
</script></html>)HTML";

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + c - 'a';
    if (c >= 'A' && c <= 'F') return 10 + c - 'A';
    return -1;
}

bool valid_profile(const char *ssid, const char *password, int slot) {
    const size_t ssid_len = std::strlen(ssid), password_len = std::strlen(password);
    if (!ssid_len || ssid_len > 32 || password_len > 64 ||
        (password_len > 0 && password_len < 8) || slot < -1 || slot > 1) return false;
    if (password_len == 64) {
        for (size_t i = 0; i < password_len; ++i)
            if (hex_value(password[i]) < 0) return false;
    }
    return true;
}

bool decode_field(const char *input, char *out, size_t capacity) {
    size_t length = 0;
    while (*input) {
        char c = *input++;
        if (c == '+') c = ' ';
        else if (c == '%') {
            if (!input[0] || !input[1]) return false;
            const int high = hex_value(input[0]);
            const int low = hex_value(input[1]);
            if (high < 0 || low < 0) return false;
            c = static_cast<char>((high << 4) | low);
            input += 2;
        }
        if (!c || length + 1 >= capacity) return false;
        out[length++] = c;
    }
    out[length] = '\0';
    return true;
}

esp_err_t redirect_to_setup(httpd_req_t *req) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", portal_url);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, "Open the BIBI Wi-Fi setup page");
}

esp_err_t form_page(httpd_req_t *req) {
    char host[32];
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) == ESP_OK &&
        std::strcmp(host, "192.168.4.1") != 0 && std::strcmp(host, "192.168.4.1:80") != 0)
        return redirect_to_setup(req);
    ESP_LOGI(tag, "Phone opened the setup page");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, HTTPD_RESP_USE_STRLEN);
}

esp_err_t portal_not_found(httpd_req_t *req, httpd_err_code_t) {
    return redirect_to_setup(req);
}

int start_captive_dns(const esp_netif_ip_info_t &ip) {
    const int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return -1;
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(53);
    address.sin_addr.s_addr = ip.ip.addr;
    if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, &ap_interface, sizeof(ap_interface)) != 0 ||
        bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0) {
        close(fd);
        return -1;
    }

    return fd;
}

void configure_setup_dhcp() {
    // Configure the AP before it starts advertising. Restarting DHCP while
    // the phone is joining can interrupt its first address request.
    esp_netif_ip_info_t ap_ip = {};
    if (esp_netif_get_ip_info(ap_netif, &ap_ip) != ESP_OK) return;
    esp_netif_dns_info_t dns = {};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4 = ap_ip.ip;
    uint8_t offer = 1;
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_set_dns_info(ap_netif, ESP_NETIF_DNS_MAIN, &dns));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_dhcps_option(ap_netif, ESP_NETIF_OP_SET,
                                  ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof(offer)));
}

// Answer simple IPv4 DNS queries on the setup access point so the phone can
// open its built-in captive portal. The setup network does not route traffic.
void serve_captive_dns(int fd, uint32_t address) {
    if (fd < 0) return;
    uint8_t packet[528];
    sockaddr_in client = {};
    socklen_t client_len = sizeof(client);
    const int length = recvfrom(fd, packet, 512, MSG_DONTWAIT,
                                reinterpret_cast<sockaddr *>(&client), &client_len);
    if (length < 17 || (packet[2] & 0xf8) || packet[4] || packet[5] != 1) return;
    size_t end = 12;
    while (end < static_cast<size_t>(length) && packet[end]) {
        if (packet[end] > 63) return;
        end += packet[end] + 1;
    }
    if (end + 5 > static_cast<size_t>(length)) return;
    const bool answer = packet[end + 1] == 0 && packet[end + 2] == 1 &&
                        packet[end + 3] == 0 && packet[end + 4] == 1;
    end += 5;
    packet[2] = 0x80;
    packet[3] = 0;
    std::memset(packet + 6, 0, 6);
    if (answer) {
        packet[7] = 1;
        constexpr uint8_t header[] = {0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4};
        std::memcpy(packet + end, header, sizeof(header));
        end += sizeof(header);
        std::memcpy(packet + end, &address, sizeof(address));
        end += sizeof(address);
    }
    sendto(fd, packet, end, 0, reinterpret_cast<sockaddr *>(&client), client_len);
}

const char *setup_status() {
    switch (setup_state.load()) {
        case BibiWifiSetup::starting: return "starting";
        case BibiWifiSetup::connecting: return "connecting";
        case BibiWifiSetup::connected: return "connected";
        case BibiWifiSetup::bad_network: return "bad_network";
        case BibiWifiSetup::save_failed: return "save_failed";
        default: return "waiting";
    }
}

esp_err_t status_page(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, setup_status());
}

esp_err_t setup_busy(httpd_req_t *req) {
    httpd_resp_set_status(req, "503 Service Unavailable");
    return httpd_resp_sendstr(req, "Wi-Fi is busy");
}

esp_err_t networks_page(httpd_req_t *req) {
    const auto current = setup_state.load();
    if (current == BibiWifiSetup::connecting || current == BibiWifiSetup::connected)
        return setup_busy(req);
    wifi_ap_record_t records[12] = {};
    uint16_t count = sizeof(records) / sizeof(records[0]);
    if (esp_wifi_scan_start(nullptr, true) != ESP_OK) count = 0;
    else if (esp_wifi_scan_get_ap_records(&count, records) != ESP_OK) {
        esp_wifi_clear_ap_list();
        count = 0;
    }
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr_chunk(req, "[");
    bool first = true;
    for (uint16_t i = 0; i < count; ++i) {
        const auto *name = reinterpret_cast<const char *>(records[i].ssid);
        if (!*name) continue;
        bool repeated = false;
        for (uint16_t j = 0; j < i; ++j)
            if (std::strcmp(name, reinterpret_cast<const char *>(records[j].ssid)) == 0) repeated = true;
        if (repeated) continue;
        char item[200];
        char *out = item;
        if (!first) *out++ = ',';
        *out++ = '"';
        for (size_t j = 0; j < 32 && name[j]; ++j) {
            const auto byte = static_cast<unsigned char>(name[j]);
            if (byte < 0x20) out += std::snprintf(out, 7, "\\u%04x", static_cast<unsigned>(byte));
            else {
                if (byte == '"' || byte == '\\') *out++ = '\\';
                *out++ = name[j];
            }
        }
        *out++ = '"';
        *out = '\0';
        if (httpd_resp_sendstr_chunk(req, item) != ESP_OK) return ESP_FAIL;
        first = false;
    }
    httpd_resp_sendstr_chunk(req, "]");
    return httpd_resp_send_chunk(req, nullptr, 0);
}

bool is_form_content_type(const char *type) {
    constexpr char media_type[] = "application/x-www-form-urlencoded";
    constexpr auto length = sizeof(media_type) - 1;
    if (strncasecmp(type, media_type, length) != 0) return false;
    type += length;
    while (*type == ' ' || *type == '\t') ++type;
    return *type == '\0' || *type == ';';
}

esp_err_t bad_form(httpd_req_t *req, const char *reason) {
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, reason);
}

esp_err_t save_form(httpd_req_t *req) {
    char type[64];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type)) != ESP_OK ||
        !is_form_content_type(type))
        return bad_form(req, "invalid_form");
    char form[384];
    if (!req->content_len || req->content_len >= sizeof(form))
        return bad_form(req, "invalid_form");
    size_t offset = 0;
    while (offset < req->content_len) {
        const int count = httpd_req_recv(req, form + offset, req->content_len - offset);
        if (count <= 0) return ESP_FAIL;
        offset += count;
    }
    form[offset] = '\0';
    char kind_text[10] = "auto", raw_ssid[97], raw_password[193];
    Profile profile = {};
    httpd_query_key_value(form, "kind", kind_text, sizeof(kind_text));  // optional
    const WifiKind kind = std::strcmp(kind_text, "hotspot") == 0 ? WifiKind::hotspot :
                          std::strcmp(kind_text, "home") == 0 ? WifiKind::home : WifiKind::automatic;
    if (httpd_query_key_value(form, "ssid", raw_ssid, sizeof(raw_ssid)) != ESP_OK ||
        !decode_field(raw_ssid, profile.ssid, sizeof(profile.ssid)) || !profile.ssid[0])
        return bad_form(req, "invalid_ssid");
    if (httpd_query_key_value(form, "password", raw_password, sizeof(raw_password)) != ESP_OK ||
        !decode_field(raw_password, profile.password, sizeof(profile.password)))
        return bad_form(req, "invalid_password");
    const auto result = bibi_wifi_submit(profile.ssid, profile.password, kind, false);
    std::memset(&profile, 0, sizeof(profile));
    switch (result) {
        case BibiWifiSubmit::invalid: return bad_form(req, "invalid_password");
        case BibiWifiSubmit::busy: return setup_busy(req);
        case BibiWifiSubmit::choose_slot:
            httpd_resp_set_status(req, "409 Conflict");
            return httpd_resp_sendstr(req, "choose_slot");
        default: return status_page(req);
    }
}

httpd_handle_t start_portal(esp_netif_ip_info_t &ip) {
    wifi_config_t config = {};
    std::memcpy(config.ap.ssid, setup_ssid, sizeof(setup_ssid) - 1);
    config.ap.ssid_len = sizeof(setup_ssid) - 1;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::memcpy(config.ap.password, setup_password, sizeof(setup_password));
    xSemaphoreGive(state_lock);
    config.ap.channel = 1;
    config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    config.ap.max_connection = 1;
    if (esp_wifi_set_mode(WIFI_MODE_APSTA) != ESP_OK ||
        esp_wifi_set_config(WIFI_IF_AP, &config) != ESP_OK) return nullptr;

    // Wi-Fi mode changes asynchronously. Wait for the AP event to register
    // its interface before trying to bind the HTTP socket to that interface.
    for (unsigned attempt = 0; attempt < 25 && !esp_netif_is_netif_up(ap_netif); ++attempt)
        vTaskDelay(pdMS_TO_TICKS(80));
    if (!esp_netif_is_netif_up(ap_netif) || esp_netif_get_ip_info(ap_netif, &ip) != ESP_OK ||
        !ip.ip.addr) return nullptr;
    httpd_config_t http = HTTPD_DEFAULT_CONFIG();
    if (esp_netif_get_netif_impl_name(ap_netif, ap_interface.ifr_name) != ESP_OK) return nullptr;
    http.if_name = &ap_interface;
    http.stack_size = 8192;
    // A phone opens several connections for the captive portal. Leave room
    // for the listener, its control sockets, DNS and other network work.
    http.max_open_sockets = 4;
    http.recv_wait_timeout = 5;
    http.send_wait_timeout = 5;
    http.lru_purge_enable = true;
    httpd_handle_t server = nullptr;
    if (httpd_start(&server, &http) != ESP_OK) return nullptr;
    const httpd_uri_t root = {.uri = "/", .method = HTTP_GET, .handler = form_page};
    const httpd_uri_t save = {.uri = "/save", .method = HTTP_POST, .handler = save_form};
    const httpd_uri_t scan = {.uri = "/networks", .method = HTTP_GET, .handler = networks_page};
    const httpd_uri_t status = {.uri = "/status", .method = HTTP_GET, .handler = status_page};
    if (httpd_register_uri_handler(server, &root) != ESP_OK ||
        httpd_register_uri_handler(server, &save) != ESP_OK ||
        httpd_register_uri_handler(server, &scan) != ESP_OK ||
        httpd_register_uri_handler(server, &status) != ESP_OK ||
        httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, portal_not_found) != ESP_OK) {
        httpd_stop(server);
        return nullptr;
    }
    return server;
}

void save_roles() {  // with state_lock held
    nvs_handle_t handle;
    if (nvs_open("bibi_wifi", NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_blob(handle, "roles", roles, sizeof(roles)) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
}

// A phone's hotspot: a random (locally administered) address or a phone name.
bool looks_like_phone(const uint8_t *bssid, const char *ssid) {
    if (bssid[0] & 0x02) return true;
    static const char *const phones[] = {"iphone", "ipad", "android", "galaxy", "redmi", "xiaomi", "poco",
                                         "huawei", "honor", "pixel", "oneplus", "realme", "tecno", "infinix",
                                         "oppo", "vivo", "nokia", "motorola", "moto "};
    char lower[33] = {};
    for (size_t i = 0; i < 32 && ssid[i]; ++i)
        lower[i] = ssid[i] >= 'A' && ssid[i] <= 'Z' ? static_cast<char>(ssid[i] - 'A' + 'a') : ssid[i];
    for (const char *phone : phones)
        if (std::strstr(lower, phone)) return true;
    return false;
}

// Learns the role of a saved network from its access point unless the person chose it.
void guess_role(int slot, const uint8_t *bssid) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (slot >= 0 && slot < 2 && profiles[slot].ssid[0] && (roles[slot] == unknown || roles[slot] == guessed_hotspot)) {
        const bool phone = looks_like_phone(bssid, profiles[slot].ssid);
        const int8_t updated = phone ? guessed_hotspot : unknown;
        if (updated != roles[slot]) {
            roles[slot] = updated;
            save_roles();
            ESP_LOGI(tag, "Wi-Fi profile %d looks like %s", slot + 1, phone ? "a phone hotspot" : "a home network");
        }
    }
    xSemaphoreGive(state_lock);
}

// The slot of the phone's hotspot, -1 none; a chosen one wins over a guess. With state_lock.
int hotspot_index() {
    for (int slot = 0; slot < 2; ++slot)
        if (roles[slot] == hotspot && profiles[slot].ssid[0]) return slot;
    for (int slot = 0; slot < 2; ++slot)
        if (roles[slot] == guessed_hotspot && profiles[slot].ssid[0]) return slot;
    return -1;
}

// The saved slots in the order to try them: the hotspot first, then home. With state_lock.
int priority_order(int out[2]) {
    const int first = hotspot_index();
    int count = 0;
    if (first >= 0) out[count++] = first;
    for (int slot = 0; slot < 2; ++slot)
        if (slot != first && profiles[slot].ssid[0]) out[count++] = slot;
    return count;
}

struct Visible {
    bool seen[2];
    int8_t rssi[2];
};

// One quick look around (about 1.5 s) for the saved networks.
Visible look_around() {
    Visible visible = {};
    wifi_scan_config_t config = {};
    config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    config.scan_time.active.min = 50;
    config.scan_time.active.max = 110;
    if (esp_wifi_scan_start(&config, true) != ESP_OK) return visible;
    uint16_t count = 0;
    esp_wifi_scan_get_ap_num(&count);
    wifi_ap_record_t records[16];
    uint16_t wanted = count < 16 ? count : 16;
    if (esp_wifi_scan_get_ap_records(&wanted, records) != ESP_OK) wanted = 0;
    esp_wifi_clear_ap_list();
    Profile saved[2];
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::memcpy(saved, profiles, sizeof(saved));
    xSemaphoreGive(state_lock);
    for (uint16_t i = 0; i < wanted; ++i) {
        const auto *name = reinterpret_cast<const char *>(records[i].ssid);
        for (int slot = 0; slot < 2; ++slot) {
            if (!saved[slot].ssid[0] || std::strncmp(name, saved[slot].ssid, 32) != 0) continue;
            if (!visible.seen[slot] || records[i].rssi > visible.rssi[slot]) {
                visible.seen[slot] = true;
                visible.rssi[slot] = records[i].rssi;
                guess_role(slot, records[i].bssid);
            }
        }
    }
    return visible;
}

void start_connection(const Profile &profile) {
    wifi_config_t config = {};
    std::memcpy(config.sta.ssid, profile.ssid, sizeof(config.sta.ssid));
    std::memcpy(config.sta.password, profile.password, sizeof(config.sta.password));
    config.sta.threshold.authmode = profile.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    config.sta.listen_interval = 3;
    online = false;
    esp_wifi_disconnect();
    set_status("connecting", profile.ssid);
    if (esp_wifi_set_config(WIFI_IF_STA, &config) == ESP_OK) esp_wifi_connect();
}

void connection_task(void *) {
    unsigned configured_revision = ~0u;
    TickType_t deadline = 0;
    unsigned slot = 0;
    bool was_online = false;
    httpd_handle_t portal = nullptr;
    Profile selected = {};
    bool setup = false;
    bool probing = false;
    bool setup_completed = false;
    int dns = -1;
    esp_netif_ip_info_t setup_ip = {};
    TickType_t portal_retry = 0;
    Profile trial = {};
    int trial_slot = -1;
    // The networks to try, best first, from the last look around.
    int queue[2] = {};
    int queue_count = 0, queue_pos = 0;
    TickType_t next_hotspot_check = 0, retry_at = 0, retry_delay = 0;
    TickType_t paused_until[2] = {};
    bool rest_after_round = false;  // the round was blind: rest before looking again
    int moving_to = -1;             // the hotspot BIBI is moving to from home
    auto expired = [](TickType_t now, TickType_t at) { return static_cast<int32_t>(now - at) >= 0; };
    auto try_queued = [&](TickType_t now) {
        slot = queue[queue_pos++];
        xSemaphoreTake(state_lock, portMAX_DELAY);
        selected = profiles[slot];
        current_slot = -1;
        xSemaphoreGive(state_lock);
        deadline = now + attempt_timeout;
        ESP_LOGI(tag, "Trying Wi-Fi profile %u", slot + 1);
        start_connection(selected);
    };
    wifi_ps_type_t applied_ps = WIFI_PS_MIN_MODEM;
    TickType_t ps_retry = xTaskGetTickCount();
    for (;;) {
        const TickType_t now = xTaskGetTickCount();
        const bool wants_setup = setup_requested;
        const wifi_ps_type_t desired_ps = !wants_setup && online && bibi_ui_resting() ?
            WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM;
        if (desired_ps != applied_ps && expired(now, ps_retry)) {
            if (esp_wifi_set_ps(desired_ps) == ESP_OK) applied_ps = desired_ps;
            else ps_retry = now + pdMS_TO_TICKS(2000);
        }
        if (wants_setup != setup) {
            setup = wants_setup;
            probing = false;
            if (setup) {
                setup_completed = false;
                online = false;
                was_online = false;
                esp_wifi_disconnect();
                portal_retry = now;
            } else {
                if (dns >= 0) close(dns);
                dns = -1;
                if (portal) httpd_stop(portal);
                portal = nullptr;
                esp_wifi_set_mode(WIFI_MODE_STA);
                if (setup_completed) {
                    configured_revision = revision;
                    selected = trial;
                    slot = trial_slot;
                    queue_count = queue_pos = 0;
                } else {
                    configured_revision = ~0u;
                    online = false;
                    was_online = false;
                }
            }
        }
        if (setup && !portal && static_cast<int32_t>(now - portal_retry) >= 0) {
            portal = start_portal(setup_ip);
            if (portal) {
                dns = start_captive_dns(setup_ip);
                setup_state = BibiWifiSetup::waiting;
                ESP_LOGI(tag, "Setup portal ready on the BIBI access point (automatic prompt: %s)",
                         dns >= 0 ? "enabled" : "unavailable");
            } else {
                ESP_LOGE(tag, "Setup portal failed to start; retrying");
                esp_wifi_set_mode(WIFI_MODE_STA);
                portal_retry = xTaskGetTickCount() + pdMS_TO_TICKS(1000);
            }
        }
        if (setup && portal) {
            serve_captive_dns(dns, setup_ip.ip.addr);
            if (setup_completed) {
                if (static_cast<int32_t>(now - deadline) >= 0) setup_requested = false;
            } else if (probing) {
                if (online) {
                    probing = false;
                    if (setup_requested && bibi_wifi_save(trial.ssid, trial.password, trial_slot, trial_kind)) {
                        setup_state = BibiWifiSetup::connected;
                        setup_completed = true;
                        // Keep the setup network (and Bluetooth) a little longer so the
                        // phone can read the result before they disappear.
                        deadline = xTaskGetTickCount() + pdMS_TO_TICKS(4000);
                        ESP_LOGI(tag, "Setup joined Wi-Fi and saved profile %d", trial_slot + 1);
                    } else {
                        setup_state = BibiWifiSetup::save_failed;
                        esp_wifi_disconnect();
                    }
                } else if (static_cast<int32_t>(now - deadline) >= 0) {
                    probing = false;
                    setup_state = BibiWifiSetup::bad_network;
                    esp_wifi_disconnect();
                }
            } else {
                xSemaphoreTake(state_lock, portMAX_DELAY);
                if (candidate_queued) {
                    trial = candidate;
                    trial_slot = candidate_slot;
                    trial_kind = candidate_kind;
                    candidate = {};
                    candidate_queued = false;
                    probing = true;
                }
                xSemaphoreGive(state_lock);
                if (probing) {
                    deadline = now + attempt_timeout;
                    start_connection(trial);
                }
            }
        } else if (!setup) {
            const unsigned saved_revision = revision;
            const bool connected = online;
            const bool rotate = try_next.exchange(false);
            if (connected && !was_online) {
                set_status("connected", selected.ssid);
                ESP_LOGI(tag, "Wi-Fi profile %u connected", slot + 1);
                wifi_ap_record_t ap = {};
                if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) guess_role(slot, ap.bssid);
                xSemaphoreTake(state_lock, portMAX_DELAY);
                current_slot = slot;
                xSemaphoreGive(state_lock);
                next_hotspot_check = now + hotspot_check_every;
                retry_delay = 0;
                rest_after_round = false;
                // Seen but would not let BIBI in (a new password?): do not leave home for it every two minutes.
                if (moving_to >= 0 && moving_to != static_cast<int>(slot)) paused_until[moving_to] = now + no_internet_pause;
                moving_to = -1;
            }
            bool replan = saved_revision != configured_revision;
            if (rotate && connected) {
                // Connected, but the server cannot be reached: try the other network for a while.
                paused_until[slot] = now + no_internet_pause;
                replan = true;
            }
            if (connected && !replan) {
                was_online = true;
                // On the home network: move to the phone's hotspot as soon as it is around.
                xSemaphoreTake(state_lock, portMAX_DELAY);
                const int phone = hotspot_index();
                xSemaphoreGive(state_lock);
                if (phone >= 0 && phone != static_cast<int>(slot) && expired(now, next_hotspot_check) &&
                    expired(now, paused_until[phone])) {
                    next_hotspot_check = now + hotspot_check_every;
                    const Visible visible = look_around();
                    if (visible.seen[phone] && visible.rssi[phone] >= hotspot_min_rssi) {
                        ESP_LOGI(tag, "The phone's hotspot is around; moving to it");
                        queue[0] = phone;
                        queue[1] = static_cast<int>(slot);
                        queue_count = 2;
                        queue_pos = 0;
                        moving_to = phone;
                        try_queued(xTaskGetTickCount());
                        was_online = false;
                    }
                }
            } else if (replan || was_online || expired(now, deadline)) {
                if (replan || was_online) {
                    configured_revision = saved_revision;
                    queue_count = queue_pos = 0;
                    retry_at = now;
                }
                if (queue_pos >= queue_count && rest_after_round) {
                    rest_after_round = false;
                    retry_at = now + retry_delay;
                }
                if (queue_pos < queue_count) {
                    try_queued(now);
                } else if (expired(now, retry_at)) {
                    // Look around and take the best saved network: the hotspot, then home.
                    online = false;
                    esp_wifi_disconnect();
                    set_status("searching");
                    const Visible visible = look_around();
                    int order[2];
                    xSemaphoreTake(state_lock, portMAX_DELAY);
                    const int saved = priority_order(order);
                    current_slot = -1;
                    xSemaphoreGive(state_lock);
                    queue_count = queue_pos = 0;
                    const TickType_t after = xTaskGetTickCount();
                    for (int pass = 0; pass < 2 && !queue_count; ++pass)  // a paused network only when nothing else
                        for (int i = 0; i < saved; ++i)
                            if (visible.seen[order[i]] && (pass || expired(after, paused_until[order[i]])))
                                queue[queue_count++] = order[i];
                    if (!queue_count) {
                        // Nothing in sight: the network may be hidden. Try them blindly, then rest longer.
                        for (int i = 0; i < saved; ++i) queue[queue_count++] = order[i];
                        retry_delay = retry_delay ? std::min<TickType_t>(retry_delay * 2, pdMS_TO_TICKS(60000))
                                                  : pdMS_TO_TICKS(5000);
                        rest_after_round = true;
                    } else {
                        retry_delay = 0;
                    }
                    retry_at = after;
                    if (queue_count) try_queued(after);
                    else set_status("not-configured");
                }
                was_online = false;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
}

void bibi_wifi_init() {
    state_lock = xSemaphoreCreateMutex();
    configASSERT(state_lock);
    load_profiles();
    ESP_ERROR_CHECK(esp_netif_init());
    const esp_err_t loop = esp_event_loop_create_default();
    if (loop != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(loop);
    esp_netif_create_default_wifi_sta();
    ap_netif = esp_netif_create_default_wifi_ap();
    configure_setup_dhcp();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ASSIGNED_IP_TO_CLIENT, wifi_event, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    // Wall clock for the home screen. SNTP keeps retrying until Wi-Fi is up.
    setenv("TZ", "MSK-3", 1);
    tzset();
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_sntp_init(&sntp));
    const auto started = xTaskCreatePinnedToCore(connection_task, "bibi_wifi", 8192, nullptr, 4, nullptr, 0);
    configASSERT(started == pdPASS);
}

bool bibi_wifi_ready() { return online && !bibi_wifi_setup_active(); }

void bibi_wifi_try_next() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (profiles[0].ssid[0] && profiles[1].ssid[0]) try_next = true;
    xSemaphoreGive(state_lock);
}

bool bibi_wifi_has_profiles() {
    if (!state_lock) return false;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool configured = profiles[0].ssid[0] || profiles[1].ssid[0];
    xSemaphoreGive(state_lock);
    return configured;
}

bool bibi_wifi_save(const char *ssid, const char *password, int slot, WifiKind kind) {
    const size_t ssid_len = std::strlen(ssid), password_len = std::strlen(password);
    if (!valid_profile(ssid, password, slot)) return false;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (slot < 0) {
        if (!profiles[0].ssid[0] || std::strcmp(profiles[0].ssid, ssid) == 0) slot = 0;
        else slot = 1;
    }
    Profile updated[2] = {profiles[0], profiles[1]};
    updated[slot] = {};
    std::memcpy(updated[slot].ssid, ssid, ssid_len);
    std::memcpy(updated[slot].password, password, password_len);
    nvs_handle_t handle;
    esp_err_t result = nvs_open("bibi_wifi", NVS_READWRITE, &handle);
    if (result == ESP_OK) {
        result = nvs_set_blob(handle, "profiles_v1", updated, sizeof(updated));
        if (result == ESP_OK) result = nvs_commit(handle);
        nvs_close(handle);
    }
    if (result == ESP_OK) {
        std::memcpy(profiles, updated, sizeof(profiles));
        roles[slot] = kind == WifiKind::hotspot ? hotspot : kind == WifiKind::home ? home : unknown;
        if (kind == WifiKind::hotspot && (roles[slot ^ 1] == hotspot || roles[slot ^ 1] == guessed_hotspot))
            roles[slot ^ 1] = unknown;  // one hotspot
        save_roles();
        ++revision;
    }
    xSemaphoreGive(state_lock);
    return result == ESP_OK;
}

BibiWifiSubmit bibi_wifi_submit(const char *ssid, const char *password, WifiKind kind, bool replace_backup) {
    if (!valid_profile(ssid, password, -1)) return BibiWifiSubmit::invalid;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const auto state = setup_state.load();
    if (!setup_requested || state == BibiWifiSetup::starting ||
        state == BibiWifiSetup::connecting || state == BibiWifiSetup::connected) {
        xSemaphoreGive(state_lock);
        return BibiWifiSubmit::busy;
    }
    int target = -1;
    for (int i = 0; i < 2; ++i)
        if (std::strcmp(profiles[i].ssid, ssid) == 0) target = i;
    for (int i = 0; i < 2 && target < 0; ++i)
        if (!profiles[i].ssid[0]) target = i;
    if (target < 0) {
        // Both slots hold other networks: replace the one with the same role.
        const int phone = hotspot_index();
        if (kind == WifiKind::hotspot) target = phone >= 0 ? phone : roles[0] == home ? 1 : 0;
        else if (kind == WifiKind::home) target = phone >= 0 ? phone ^ 1 : roles[0] == home ? 0 : 1;
        else if (replace_backup) target = phone >= 0 ? phone ^ 1 : 1;
    }
    if (target >= 0) {
        candidate = {};
        std::strncpy(candidate.ssid, ssid, sizeof(candidate.ssid) - 1);
        std::strncpy(candidate.password, password, sizeof(candidate.password) - 1);
        std::strncpy(setup_network, ssid, sizeof(setup_network) - 1);
        candidate_slot = target;
        candidate_kind = kind;
        candidate_queued = true;
        setup_state = BibiWifiSetup::connecting;
    }
    xSemaphoreGive(state_lock);
    return target < 0 ? BibiWifiSubmit::choose_slot : BibiWifiSubmit::queued;
}

void bibi_wifi_setup_status(char *out, size_t capacity) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::snprintf(out, capacity, "%s:%s", setup_status(), setup_network);
    xSemaphoreGive(state_lock);
}

void bibi_wifi_describe(char *out, size_t capacity) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (!profiles[0].ssid[0] && !profiles[1].ssid[0]) std::snprintf(out, capacity, "Не настроен");
    else if (current_slot < 0 || !online) std::snprintf(out, capacity, "Ищем сеть…");
    else std::snprintf(out, capacity, "%s: %s", current_slot == hotspot_index() ? "Телефон" : "Дом",
                       profiles[current_slot].ssid);
    xSemaphoreGive(state_lock);
}

void bibi_wifi_status(char *out, size_t capacity) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::snprintf(out, capacity, "%s", status_text);
    xSemaphoreGive(state_lock);
}

void bibi_wifi_begin_setup(char (&password)[9]) {
    std::snprintf(password, sizeof(password), "%08lu",
                  static_cast<unsigned long>(esp_random() % 100000000u));
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::memcpy(setup_password, password, sizeof(setup_password));
    candidate_queued = false;
    candidate = {};
    setup_network[0] = '\0';
    setup_state = BibiWifiSetup::starting;
    phone_joined = false;
    xSemaphoreGive(state_lock);
    setup_requested = true;
}

void bibi_wifi_end_setup() { setup_requested = false; }
BibiWifiSetup bibi_wifi_setup_state() { return setup_state.load(); }
bool bibi_wifi_setup_phone_joined() { return phone_joined.load(); }
bool bibi_wifi_setup_active() {
    return setup_requested.load() || esp_netif_is_netif_up(ap_netif);
}
