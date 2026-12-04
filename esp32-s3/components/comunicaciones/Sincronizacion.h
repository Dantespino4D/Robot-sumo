#ifndef SINCRONIZACION_H
#define SINCRONIZACION_H

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "cJSON.h"
#include <cstddef>
#include <cstdint>

class Almacenamiento;
class Mqtt;

enum class EstadoSync : uint8_t {
	IDLE = 0,
	PUBLICANDO,
	ESPERANDO_ACK,
	BORRANDO,
	COMPLETO,
	ERROR,
};

struct ProgresoSync {
	char matchId[32];
	uint8_t estado;
	uint32_t bytesEnviados;
	uint32_t bytesTotal;
	uint32_t chunksEnviados;
	uint32_t chunksTotal;
	char mensaje[64];
};

class Sincronizacion{
	public:
		static constexpr int MATCH_MAX = 32;

		Sincronizacion(Almacenamiento* a, Mqtt* m);
		void begin();
		bool solicitar(const char* matchId);
		void encolarAck(const char* datos, size_t largo);
		ProgresoSync getProgreso();
		bool ocupado() const { return activo; }
		bool mqttConectado() const;

	private:
		static constexpr int COLA_ACK = 4;
		static constexpr int ACK_MAX = 512;
		static constexpr int CHUNK_SIZE = 2048;
		static constexpr uint32_t TIMEOUT_ACK_MS = 30000;

		struct AckEntrante {
			uint16_t largo;
			char texto[ACK_MAX];
		};

		Almacenamiento* alm;
		Mqtt* mq;
		QueueHandle_t colaSolicitudes;
		QueueHandle_t colaAcks;
		StaticQueue_t tcbSolicitudes;
		StaticQueue_t tcbAcks;
		uint8_t storageSolicitudes[MATCH_MAX];
		uint8_t storageAcks[COLA_ACK * sizeof(AckEntrante)];
		TaskHandle_t tarea;
		StaticTask_t tcbTarea;
		StackType_t stackTarea[16384];
		ProgresoSync progreso;
		portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
		volatile bool activo;

		static void tareaFn(void* arg);
		void ejecutar(const char* matchId);
		void fijarProgreso(EstadoSync estado, const char* mensaje);
		void actualizarProgreso(uint32_t bytes, uint32_t chunks);
		bool publicarJson(cJSON* raiz, const char* topico);
		static uint32_t crc32Update(uint32_t crc, const uint8_t* datos, size_t largo);
};

#endif
