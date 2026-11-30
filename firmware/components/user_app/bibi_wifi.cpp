#include "bibi_wifi.h"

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
#include "lwip/sockets.h"

namespace {
constexpr char tag[] = "BIBI_WIFI";
constexpr char setup_ssid[] = "BIBI-Setup";
constexpr char portal_url[] = "http://192.168.4.1/";
constexpr TickType_t attempt_timeout = pdMS_TO_TICKS(12000);

struct Profile {
    char ssid[33];
    char password[65];
};

Profile profiles[2] = {};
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
int preferred_slot = 0;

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
    nvs_close(handle);
    for (auto &profile : profiles) {
        profile.ssid[32] = '\0';
        profile.password[64] = '\0';
    }
}

constexpr char page[] = R"HTML(<!doctype html><html lang="ru"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>БИБИ · Wi-Fi</title>
<style>*{box-sizing:border-box}body{margin:0;background:#171423;color:#292038;font:16px system-ui,sans-serif}
main{max-width:27rem;margin:7vh auto;padding:1.6rem;background:#fff8f7;border-radius:1.5rem}
h1{margin:.1em 0}p{line-height:1.45;color:#554a64}label{display:block;font-weight:600}
input,select,button{width:100%;font:inherit;padding:.8em;margin:.35em 0 .8em;border:1px solid #cfc5dc;border-radius:.7em}
button{background:#6248aa;color:white;font-weight:700;border:0}button:disabled{opacity:.65}
.secondary{background:#eee6f8;color:#38276b}details{margin-bottom:.8em}summary{cursor:pointer}
#status{min-height:3em;font-weight:600} @media(max-width:480px){main{margin:1rem}}</style>
<main><h1>Подключим БИБИ</h1><p>Выбери домашний Wi-Fi и введи пароль. После подключения продолжай на экране БИБИ.</p>
<form id="setup" method="post" action="/save">
<label for="networks">Сети 2,4 ГГц</label><select id="networks"><option value="">Ищем сети…</option></select>
<details id="manual"><summary>Ввести название вручную</summary>
<label>Название Wi-Fi<input name="ssid" maxlength="32" autocomplete="off" autocapitalize="none" spellcheck="false"></label></details>
<label>Пароль Wi-Fi<input name="password" type="password" maxlength="64" autocomplete="new-password"></label>
<label><input id="showPassword" type="checkbox" style="width:auto;margin:0 .4em .8em 0">Показать пароль</label>
<details id="slotOptions"><summary>Основная или запасная сеть</summary><label>Куда сохранить<select name="slot" id="slot">
<option value="-1">Выбрать автоматически</option><option value="0">Основная сеть</option><option value="1">Запасная сеть</option>
</select></label></details>
<button id="connect">Подключить БИБИ</button><button id="refresh" class="secondary" type="button">Обновить список сетей</button>
</form><p id="status" role="status">Если страница закроется, посмотри на экран БИБИ.</p></main>
<script>
const form=document.querySelector('#setup'), list=document.querySelector('#networks');
const statusText=document.querySelector('#status'), connect=document.querySelector('#connect'), refresh=document.querySelector('#refresh');
const messages={connecting:'БИБИ подключается к сети…',connected:'Wi-Fi сохранён. БИБИ подключится к серверу. Посмотри на экран брелока.',
bad_network:'Подключиться не получилось. Проверь пароль и выбери сеть 2,4 ГГц.',
save_failed:'Не удалось сохранить сеть. Попробуй ещё раз.'};
let applying=false, timer;
function show(state){
 if(messages[state])statusText.textContent=messages[state];
 applying=state==='connecting';
 connect.disabled=applying||state==='connected'; refresh.disabled=connect.disabled;
 if(applying)timer=setTimeout(poll,950);
 if(state==='connected')form.elements.password.value='';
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
refresh.onclick=scan;
document.querySelector('#showPassword').onchange=event=>{
 form.elements.password.type=event.target.checked?'text':'password';
};
form.onsubmit=async event=>{
 event.preventDefault();
 if(!form.elements.ssid.value){statusText.textContent='Выбери сеть или введи её название.';return;}
 clearTimeout(timer);show('connecting');clearTimeout(timer);
 try{
  const response=await fetch('/save',{method:'POST',body:new URLSearchParams(new FormData(form))});
  if(response.status===409){
    applying=false; connect.disabled=refresh.disabled=false; document.querySelector('#slotOptions').open=true;
    statusText.textContent='Обе сети уже сохранены. Выбери, какую заменить.'; return;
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
    char slot[3], raw_ssid[97], raw_password[193];
    Profile profile = {};
    if (httpd_query_key_value(form, "slot", slot, sizeof(slot)) != ESP_OK ||
        (std::strcmp(slot, "-1") && std::strcmp(slot, "0") && std::strcmp(slot, "1")))
        return bad_form(req, "invalid_form");
    if (httpd_query_key_value(form, "ssid", raw_ssid, sizeof(raw_ssid)) != ESP_OK ||
        !decode_field(raw_ssid, profile.ssid, sizeof(profile.ssid)) || !profile.ssid[0])
        return bad_form(req, "invalid_ssid");
    if (httpd_query_key_value(form, "password", raw_password, sizeof(raw_password)) != ESP_OK ||
        !decode_field(raw_password, profile.password, sizeof(profile.password)))
        return bad_form(req, "invalid_password");
    const int target = slot[0] == '-' ? -1 : slot[0] - '0';
    const auto result = bibi_wifi_submit(profile.ssid, profile.password, target, false);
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

void start_connection(const Profile &profile) {
    wifi_config_t config = {};
    std::memcpy(config.sta.ssid, profile.ssid, sizeof(config.sta.ssid));
    std::memcpy(config.sta.password, profile.password, sizeof(config.sta.password));
    config.sta.threshold.authmode = profile.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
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
    for (;;) {
        const TickType_t now = xTaskGetTickCount();
        const bool wants_setup = setup_requested;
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
                    if (setup_requested && bibi_wifi_save(trial.ssid, trial.password, trial_slot)) {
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
            }
            if (rotate || saved_revision != configured_revision || (!connected &&
                (was_online || static_cast<int32_t>(now - deadline) >= 0))) {
                xSemaphoreTake(state_lock, portMAX_DELAY);
                if (saved_revision != configured_revision) slot = preferred_slot;
                else if (rotate || !was_online) slot ^= 1u;
                if (!profiles[slot].ssid[0]) slot ^= 1u;
                selected = profiles[slot];
                xSemaphoreGive(state_lock);
                configured_revision = saved_revision;
                deadline = now + attempt_timeout;
                if (selected.ssid[0]) {
                    ESP_LOGI(tag, "Trying Wi-Fi profile %u", slot + 1);
                    start_connection(selected);
                } else {
                    set_status("not-configured");
                }
                was_online = false;
            } else {
                was_online = connected;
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

bool bibi_wifi_save(const char *ssid, const char *password, int slot) {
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
        preferred_slot = slot;
        ++revision;
    }
    xSemaphoreGive(state_lock);
    return result == ESP_OK;
}

BibiWifiSubmit bibi_wifi_submit(const char *ssid, const char *password, int slot, bool replace_backup) {
    if (!valid_profile(ssid, password, slot)) return BibiWifiSubmit::invalid;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const auto state = setup_state.load();
    if (!setup_requested || state == BibiWifiSetup::starting ||
        state == BibiWifiSetup::connecting || state == BibiWifiSetup::connected) {
        xSemaphoreGive(state_lock);
        return BibiWifiSubmit::busy;
    }
    int target = slot;
    if (target < 0) {
        for (int i = 0; i < 2; ++i)
            if (std::strcmp(profiles[i].ssid, ssid) == 0) target = i;
        for (int i = 0; i < 2 && target < 0; ++i)
            if (!profiles[i].ssid[0]) target = i;
        if (target < 0 && replace_backup) target = 1;
    }
    if (target >= 0) {
        candidate = {};
        std::strncpy(candidate.ssid, ssid, sizeof(candidate.ssid) - 1);
        std::strncpy(candidate.password, password, sizeof(candidate.password) - 1);
        std::strncpy(setup_network, ssid, sizeof(setup_network) - 1);
        candidate_slot = target;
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
