#ifndef SERVIDORWEB_H
#define SERVIDORWEB_H

#include "esp_http_server.h"
#include "freertos/semphr.h"
#include "cJSON.h"
#include "Telemetria.h"
#include "RegistroCombate.h"
#include "Almacenamiento.h"
#include "MaquinaEstados.h"
#include "Wifi.h"

class ServidorWeb{
	private:
		httpd_handle_t servidor;
		SemaphoreHandle_t muxEnvio;
		portMUX_TYPE muxClientes = portMUX_INITIALIZER_UNLOCKED;
		int clientes[2];
		Telemetria* tm;
		RegistroCombate* reg;
		Almacenamiento* alm;
		MaquinaEstados* me;
		Wifi* wi;
		int modo;

		static esp_err_t manejadorHttp(httpd_req_t* req);
		static esp_err_t manejadorWs(httpd_req_t* req);
		void agregarCliente(int fd);
		void quitarCliente(int fd);
		void enviar(cJSON* raiz, int fd);
		void enviarHello(int fd);
		void enviarConfig(int fd);
		void enviarTelemetria(int fd);

	public:
		ServidorWeb(Telemetria* t, RegistroCombate* r, Almacenamiento* a, MaquinaEstados* m, Wifi* w, int _modo);
		void begin();
		void difundir();
};

#endif
