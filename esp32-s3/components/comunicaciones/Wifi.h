#ifndef WIFI_H
#define WIFI_H

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_event.h"
#include "esp_bit_defs.h"
#include "esp_timer.h"

#define WIFI CONFIG_WIFI_SSID
#define WIFI_PASS_CRED CONFIG_WIFI_PASSWORD
#define WIFI_AP CONFIG_WIFI_AP_SSID
#define WIFI_AP_PASS CONFIG_WIFI_AP_PASSWORD
#define WIFI_CONNECTED BIT0

class Wifi{
	private:
		EventGroupHandle_t e;
		int intentos;
		esp_timer_handle_t reintento;
		bool staConfigurado;
		void wifi();
		static void evento(void* arg, esp_event_base_t base, int32_t id, void* data);
		static void reintentar(void* arg);
		static void mdns();
	public:
		Wifi();
		void begin();
		bool getStaConectado();
		int getClientesAp();
		void signalW(int* _signal);
};
#endif
