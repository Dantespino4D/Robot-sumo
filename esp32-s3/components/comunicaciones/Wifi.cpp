#include "Wifi.h"
#include "freertos/FreeRTOS.h"
#include "esp_bit_defs.h"
#include "esp_err.h"
#include "esp_netif_types.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_wifi_types.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "mdns.h"

static const char* TAG = "wifi";

Wifi::Wifi() :
	e(nullptr),
	intentos(0)
{}

void Wifi::begin(){
	e = xEventGroupCreate();

	esp_netif_create_default_wifi_sta();
	esp_netif_create_default_wifi_ap();

	intentos = 0;

	wifi();
}

void Wifi::wifi(){
	wifi_init_config_t conf = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&conf));

	ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &Wifi::evento, this, NULL));
	ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &Wifi::evento, this, NULL));

	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));

	wifi_config_t sta = {};
	snprintf((char*)sta.sta.ssid, sizeof(sta.sta.ssid), "%s", WIFI);
	snprintf((char*)sta.sta.password, sizeof(sta.sta.password), "%s", WIFI_PASS_CRED);
	sta.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
	ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));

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

	ESP_LOGI(TAG, "AP '%s' disponible; STA '%s' conectando en segundo plano", WIFI_AP, WIFI);
}

void Wifi::evento(void* arg, esp_event_base_t base, int32_t id, void* data){
	Wifi* self = (Wifi*) arg;
	if(base == WIFI_EVENT && id == WIFI_EVENT_STA_START){
		esp_wifi_connect();
	}else if(base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED){
		self->intentos++;
		xEventGroupClearBits(self->e, WIFI_CONNECTED);
		esp_err_t err = esp_wifi_connect();
		if(err != ESP_OK){
			ESP_LOGW(TAG, "reintento STA %d no programado: %s", self->intentos, esp_err_to_name(err));
		}else if(self->intentos <= 5 || (self->intentos % 20) == 0){
			ESP_LOGW(TAG, "STA sin conexion, reintento %d; el AP sigue activo", self->intentos);
		}
	}else if(base == IP_EVENT && id == IP_EVENT_STA_GOT_IP){
		self->intentos = 0;
		self->mdns();
		xEventGroupSetBits(self->e, WIFI_CONNECTED);
		ESP_LOGI(TAG, "STA conectado");
	}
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
