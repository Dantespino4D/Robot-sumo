#ifndef SERVIDORWEB_H
#define SERVIDORWEB_H

#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "cJSON.h"
#include "Telemetria.h"
#include "RegistroCombate.h"
#include "Almacenamiento.h"
#include "MaquinaEstados.h"
#include "Wifi.h"
#include "ConfiguracionRobot.h"
#include "GestorPerfiles.h"
#include "Sincronizacion.h"

constexpr int WEB_COLA_COMANDOS = 4;
constexpr int WEB_COLA_CONFIG = 1;
constexpr int WEB_COLA_PERFILES = 2;
constexpr int WEB_COMANDO_MAX = 1024;

struct ComandoEntrante {
	int fd = -1;
	uint16_t largo = 0;
	char texto[WEB_COMANDO_MAX + 1] = {0};
};

enum : uint8_t {
	PERFIL_LISTAR = 1,
	PERFIL_GUARDAR = 2,
	PERFIL_CARGAR = 3,
	PERFIL_BORRAR = 4,
};

struct SolicitudPerfil {
	int fd = -1;
	char requestId[32] = {0};
	uint8_t tipo = 0;
	char nombre[GestorPerfiles::NOMBRE_MAX + 1] = {0};
	char json[GestorPerfiles::JSON_MAX] = {0};
};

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
		Sincronizacion* sync;
		int modo;

		QueueHandle_t colaComandos = nullptr;
		QueueHandle_t colaConfig = nullptr;
		StaticQueue_t tcbColaComandos;
		StaticQueue_t tcbColaConfig;
		uint8_t storageColaComandos[WEB_COLA_COMANDOS * sizeof(ComandoEntrante)];
		uint8_t storageColaConfig[WEB_COLA_CONFIG * sizeof(ConfiguracionSolicitud)];

		TaskHandle_t tareaComandos = nullptr;
		TaskHandle_t tareaConfig = nullptr;
		StaticTask_t tcbTareaComandos;
		StaticTask_t tcbTareaConfig;
		StackType_t stackComandos[8192];
		StackType_t stackConfig[4096];

		GestorPerfiles perfiles;
		QueueHandle_t colaPerfiles = nullptr;
		StaticQueue_t tcbColaPerfiles;
		uint8_t storageColaPerfiles[WEB_COLA_PERFILES * sizeof(SolicitudPerfil)];
		TaskHandle_t tareaPerfiles = nullptr;
		StaticTask_t tcbTareaPerfiles;
		StackType_t stackPerfiles[12288];

		static esp_err_t manejadorHttp(httpd_req_t* req);
		static esp_err_t manejadorWs(httpd_req_t* req);
		static void tareaComandosFn(void* arg);
		static void tareaConfigFn(void* arg);
		static void tareaPerfilesFn(void* arg);
		bool agregarCliente(int fd);
		void quitarCliente(int fd);
		bool encolarComando(int fd, const uint8_t* datos, size_t largo);
		bool encolarPerfil(const SolicitudPerfil& solicitud);
		void procesarComando(const ComandoEntrante& cmd);
		void enviarListaPerfiles(int fd, const char* requestId);
		void enviarPerfil(int fd, const char* requestId, const char* nombre, const char* json);
		void enviar(cJSON* raiz, int fd);
		void enviarHello(int fd);
		void enviarConfig(int fd, const char* requestId = nullptr);
		void enviarTelemetria(int fd);
		void enviarMatchList(int fd);
		void enviarSyncProgress(int fd);
		void enviarMqttStatus(int fd);
		void enviarAck(int fd, const char* requestId, const char* comando, const char* resultado, bool reboot, const int16_t* pwm = nullptr);
		void enviarError(int fd, const char* requestId, const char* comando, const char* codigo, const char* campo, const char* mensaje);

	public:
		ServidorWeb(Telemetria* t, RegistroCombate* r, Almacenamiento* a, MaquinaEstados* m, Wifi* w, int _modo, Sincronizacion* _sync);
		void begin();
		void difundir();
};

#endif
