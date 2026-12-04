#ifndef MQTT_H
#define MQTT_H

#include "esp_event_base.h"
#include "mqtt_client.h"
#include <cstddef>
#include <cstdint>
#include "cJSON.h"

#define BROKER CONFIG_MQTT_BROKER
#define USUARIO CONFIG_MQTT_USER
#define PASSWORD CONFIG_MQTT_PASSWORD

class Sincronizacion;

class Mqtt{
	private:
		esp_mqtt_client_handle_t cliente;
		volatile bool conectado;
		Sincronizacion* sync;

		static void evento(void* arg, esp_event_base_t base, int32_t id, void* data);
		void configuracion_json(esp_mqtt_event_handle_t evento);
		void extraer(cJSON *padre, const char* clave, const char* name);
		void extraerFloat(cJSON *padre, const char* clave, const char* name);
		void extraerM(cJSON *padre, const char* item, const char* clave1, const char* clave2);

	public:
		Mqtt();
		void begin();
		void pub(const char* men, const char* top, int q, int r);
		bool pubBin(const void* datos, size_t largo, const char* top, int q, int r);
		bool getConectado() const { return conectado; }
		void setSincronizacion(Sincronizacion* s) { sync = s; }
};

#endif
