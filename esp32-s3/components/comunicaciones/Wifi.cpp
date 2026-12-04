#include "Wifi.h"
#include "freertos/FreeRTOS.h"
#include "esp_bit_defs.h"
#include "esp_err.h"
#include "esp_netif_types.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_wifi_types.h"
#include "esp_timer.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "mdns.h"

static const char* TAG = "wifi";

Wifi::Wifi() :
	e(nullptr),
	intentos(0),
	reintento(nullptr),
	staConfigurado(false)
{}

void Wifi::begin(){
	e = xEventGroupCreate();

	esp_netif_create_default_wifi_sta();
	esp_netif_create_default_wifi_ap();

	intentos = 0;

	esp_timer_create_args_t args = {};
	args.callback = &Wifi::reintentar;
	args.arg = this;
	args.name = "wifi_reintento";
	esp_timer_create(&args, &reintento);

	wifi();
}

void Wifi::wifi(){
	wifi_init_config_t conf = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&conf));

	ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &Wifi::evento, this, NULL));
	ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &Wifi::evento, this, NULL));

	staConfigurado = strlen(WIFI) > 0 && strcmp(WIFI, "myssid") != 0;
	ESP_ERROR_CHECK(esp_wifi_set_mode(staConfigurado ? WIFI_MODE_APSTA : WIFI_MODE_AP));

	wifi_config_t sta = {};
	snprintf((char*)sta.sta.ssid, sizeof(sta.sta.ssid), "%s", WIFI);
	snprintf((char*)sta.sta.password, sizeof(sta.sta.password), "%s", WIFI_PASS_CRED);
	sta.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
	if(staConfigurado){
		ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
	}

	wifi_config_t ap = {};
	snprintf((char*)ap.ap.ssid, sizeof(ap.ap.ssid), "%s", WIFI_AP);
	ap.ap.ssid_len = strlen(WIFI_AP);
	snprintf((char*)ap.ap.password, sizeof(ap.ap.password), "%s", WIFI_AP_PASS);
	ap.ap.channel = 1;
	ap.ap.max_connection = 2;
	ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
	ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));

	ESP_ERROR_CHECK(esp_wifi_start());
	esp_wifi_set_ps(WIFI_PS_NONE);

	ESP_LOGI(TAG, "AP '%s' disponible; IP 192.168.4.1", WIFI_AP);
	if(staConfigurado){
		ESP_LOGI(TAG, "STA '%s' conectando en segundo plano", WIFI);
	}else{
		ESP_LOGI(TAG, "STA sin configurar; solo AP");
	}
}

void Wifi::evento(void* arg, esp_event_base_t base, int32_t id, void* data){
	Wifi* self = (Wifi*) arg;
	if(base == WIFI_EVENT && id == WIFI_EVENT_STA_START){
		if(self->staConfigurado){
			esp_wifi_connect();
		}
	}else if(base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED){
		self->intentos++;
		xEventGroupClearBits(self->e, WIFI_CONNECTED);
		if(self->reintento != nullptr){
			esp_timer_stop(self->reintento);
			esp_timer_start_once(self->reintento, 5000000ULL);
		}else{
			esp_wifi_connect();
		}
		if(self->intentos <= 5 || (self->intentos % 20) == 0){
			ESP_LOGW(TAG, "STA sin conexion, reintento %d; el AP sigue activo", self->intentos);
		}
	}else if(base == IP_EVENT && id == IP_EVENT_STA_GOT_IP){
		if(self->reintento != nullptr){
			esp_timer_stop(self->reintento);
		}
		self->intentos = 0;
		self->mdns();
		xEventGroupSetBits(self->e, WIFI_CONNECTED);
		ip_event_got_ip_t* eventoIp = (ip_event_got_ip_t*)data;
		ESP_LOGI(TAG, "STA conectado, IP " IPSTR, IP2STR(&eventoIp->ip_info.ip));
	}
}

void Wifi::reintentar(void* arg){
	esp_wifi_connect();
}

bool Wifi::getStaConectado(){
	if(e == nullptr){
		return false;
	}
	return (xEventGroupGetBits(e) & WIFI_CONNECTED) != 0;
}

int Wifi::getClientesAp(){
	wifi_sta_list_t lista = {};
	if(esp_wifi_ap_get_sta_list(&lista) != ESP_OK){
		return 0;
	}
	return lista.num;
}

void Wifi::mdns(){
	if(mdns_init() == ESP_OK){
		mdns_hostname_set("robot-sumo");
		ESP_LOGI("MDNS", "Servicio iniciado: robot-sumo.local");
	}else{
		ESP_LOGE("MDNS", "Fallo al iniciar mDNS");
	}
}

void Wifi::signalW(int* _signal){
	wifi_ap_record_t info;
	int signal = 0;
	if(esp_wifi_sta_get_ap_info(&info) == ESP_OK){
		signal = info.rssi;
	}
	*_signal = signal;
}
