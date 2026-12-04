#include "Sincronizacion.h"
#include "Almacenamiento.h"
#include "Mqtt.h"
#include "esp_log.h"
#include "mbedtls/base64.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static const char* TAG = "sync";

Sincronizacion::Sincronizacion(Almacenamiento* a, Mqtt* m) :
	alm(a),
	mq(m),
	colaSolicitudes(nullptr),
	colaAcks(nullptr),
	tarea(nullptr),
	activo(false)
{
	memset(&progreso, 0, sizeof(progreso));
	progreso.estado = (uint8_t)EstadoSync::IDLE;
}

void Sincronizacion::begin(){
	colaSolicitudes = xQueueCreateStatic(1, MATCH_MAX, storageSolicitudes, &tcbSolicitudes);
	colaAcks = xQueueCreateStatic(COLA_ACK, sizeof(AckEntrante), storageAcks, &tcbAcks);
	if(colaSolicitudes == nullptr || colaAcks == nullptr){
		ESP_LOGE(TAG, "no se pudieron crear las colas de sincronizacion");
		return;
	}
	tarea = xTaskCreateStaticPinnedToCore(Sincronizacion::tareaFn, "syncTIG", sizeof(stackTarea), this, 1, stackTarea, &tcbTarea, 0);
}

bool Sincronizacion::solicitar(const char* matchId){
	if(matchId == nullptr || matchId[0] == '\0' || ocupado() || !Almacenamiento::nombreValido(matchId)){
		return false;
	}
	char copia[MATCH_MAX];
	snprintf(copia, sizeof(copia), "%s", matchId);
	return xQueueSend(colaSolicitudes, copia, 0) == pdTRUE;
}

void Sincronizacion::encolarAck(const char* datos, size_t largo){
	if(datos == nullptr || largo == 0 || colaAcks == nullptr){
		return;
	}
	AckEntrante ack;
	ack.largo = largo > ACK_MAX - 1 ? (uint16_t)(ACK_MAX - 1) : (uint16_t)largo;
	memcpy(ack.texto, datos, ack.largo);
	ack.texto[ack.largo] = '\0';
	xQueueSend(colaAcks, &ack, 0);
}

ProgresoSync Sincronizacion::getProgreso(){
	ProgresoSync copia;
	portENTER_CRITICAL(&mux);
	copia = progreso;
	portEXIT_CRITICAL(&mux);
	return copia;
}

bool Sincronizacion::mqttConectado() const {
	return mq != nullptr && mq->getConectado();
}

void Sincronizacion::fijarProgreso(EstadoSync estado, const char* mensaje){
	portENTER_CRITICAL(&mux);
	progreso.estado = (uint8_t)estado;
	snprintf(progreso.mensaje, sizeof(progreso.mensaje), "%s", mensaje != nullptr ? mensaje : "");
	portEXIT_CRITICAL(&mux);
}

void Sincronizacion::actualizarProgreso(uint32_t bytes, uint32_t chunks){
	portENTER_CRITICAL(&mux);
	progreso.bytesEnviados = bytes;
	progreso.chunksEnviados = chunks;
	portEXIT_CRITICAL(&mux);
}

uint32_t Sincronizacion::crc32Update(uint32_t crc, const uint8_t* datos, size_t largo){
	crc = ~crc;
	for(size_t i = 0; i < largo; i++){
		crc ^= datos[i];
		for(int bit = 0; bit < 8; bit++){
			crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
		}
	}
	return ~crc;
}

bool Sincronizacion::publicarJson(cJSON* raiz, const char* topico){
	if(raiz == nullptr || mq == nullptr){
		return false;
	}
	char* texto = cJSON_PrintUnformatted(raiz);
	cJSON_Delete(raiz);
	if(texto == nullptr){
		return false;
	}
	bool ok = mq->pubBin(texto, strlen(texto), topico, 1, 0);
	free(texto);
	return ok;
}

void Sincronizacion::ejecutar(const char* matchId){
	if(alm == nullptr || mq == nullptr){
		fijarProgreso(EstadoSync::ERROR, "sin almacenamiento o mqtt");
		return;
	}
	if(!mq->getConectado()){
		fijarProgreso(EstadoSync::ERROR, "MQTT sin conexion");
		return;
	}

	CombateArchivo archivo;
	if(!alm->abrirCombate(matchId, &archivo)){
		fijarProgreso(EstadoSync::ERROR, "combate no existe");
		return;
	}

	uint32_t totalBytes = archivo.bytes;
	uint32_t totalChunks = (totalBytes + CHUNK_SIZE - 1) / CHUNK_SIZE;
	portENTER_CRITICAL(&mux);
	snprintf(progreso.matchId, sizeof(progreso.matchId), "%s", matchId);
	progreso.bytesTotal = totalBytes;
	progreso.chunksTotal = totalChunks;
	progreso.bytesEnviados = 0;
	progreso.chunksEnviados = 0;
	progreso.estado = (uint8_t)EstadoSync::PUBLICANDO;
	progreso.mensaje[0] = '\0';
	portEXIT_CRITICAL(&mux);

	cJSON* inicio = cJSON_CreateObject();
	if(inicio == nullptr){
		alm->cerrarCombate(&archivo);
		fijarProgreso(EstadoSync::ERROR, "sin memoria");
		return;
	}
	cJSON_AddStringToObject(inicio, "match_id", matchId);
	cJSON_AddNumberToObject(inicio, "bytes", (double)totalBytes);
	cJSON_AddNumberToObject(inicio, "samples", (double)archivo.cabecera.num_muestras);
	cJSON_AddNumberToObject(inicio, "freq", (double)archivo.cabecera.freq_hz);
	cJSON_AddNumberToObject(inicio, "sample_size", (double)archivo.cabecera.tam_muestra);
	cJSON_AddNumberToObject(inicio, "uptime0_ms", (double)archivo.cabecera.uptime0_ms);
	cJSON_AddNumberToObject(inicio, "result", (double)archivo.cabecera.resultado);
	cJSON_AddNumberToObject(inicio, "chunks", (double)totalChunks);
	cJSON_AddNumberToObject(inicio, "chunk_size", CHUNK_SIZE);
	if(!publicarJson(inicio, "robot/sync/start")){
		alm->cerrarCombate(&archivo);
		fijarProgreso(EstadoSync::ERROR, "no se pudo publicar start");
		return;
	}

	uint8_t chunk[CHUNK_SIZE];
	char b64[2800];
	uint32_t crc = 0;
	uint32_t enviados = 0;
	uint32_t index = 0;
	while(true){
		size_t leido = alm->leerCombate(&archivo, chunk, sizeof(chunk));
		if(leido == 0){
			break;
		}
		crc = crc32Update(crc, chunk, leido);
		uint32_t crcChunk = crc32Update(0, chunk, leido);
		size_t b64Len = 0;
		if(mbedtls_base64_encode((unsigned char*)b64, sizeof(b64), &b64Len, chunk, leido) != 0 || b64Len >= sizeof(b64)){
			alm->cerrarCombate(&archivo);
			fijarProgreso(EstadoSync::ERROR, "fallo base64");
			return;
		}
		b64[b64Len] = '\0';

		cJSON* trozo = cJSON_CreateObject();
		if(trozo == nullptr){
			alm->cerrarCombate(&archivo);
			fijarProgreso(EstadoSync::ERROR, "sin memoria");
			return;
		}
		cJSON_AddStringToObject(trozo, "match_id", matchId);
		cJSON_AddNumberToObject(trozo, "index", (double)index);
		cJSON_AddNumberToObject(trozo, "total", (double)totalChunks);
		cJSON_AddNumberToObject(trozo, "bytes", (double)leido);
		cJSON_AddNumberToObject(trozo, "crc32", (double)crcChunk);
		cJSON_AddStringToObject(trozo, "data", b64);
		char* texto = cJSON_PrintUnformatted(trozo);
		cJSON_Delete(trozo);
		if(texto == nullptr){
			alm->cerrarCombate(&archivo);
			fijarProgreso(EstadoSync::ERROR, "fallo json");
			return;
		}

		bool ok = false;
		for(int intento = 0; intento < 5 && !ok; intento++){
			ok = mq->pubBin(texto, strlen(texto), "robot/sync/chunk", 1, 0);
			if(!ok){
				vTaskDelay(pdMS_TO_TICKS(50));
			}
		}
		free(texto);
		if(!ok){
			alm->cerrarCombate(&archivo);
			fijarProgreso(EstadoSync::ERROR, "no se pudo publicar chunk");
			return;
		}

		enviados += leido;
		index++;
		actualizarProgreso(enviados, index);
		vTaskDelay(pdMS_TO_TICKS(3));
	}
	alm->cerrarCombate(&archivo);

	if(enviados != totalBytes || index != totalChunks){
		fijarProgreso(EstadoSync::ERROR, "lectura incompleta");
		return;
	}

	cJSON* fin = cJSON_CreateObject();
	if(fin == nullptr){
		fijarProgreso(EstadoSync::ERROR, "sin memoria");
		return;
	}
	cJSON_AddStringToObject(fin, "match_id", matchId);
	cJSON_AddNumberToObject(fin, "bytes", (double)totalBytes);
	cJSON_AddNumberToObject(fin, "chunks", (double)totalChunks);
	cJSON_AddNumberToObject(fin, "crc32", (double)crc);
	if(!publicarJson(fin, "robot/sync/end")){
		fijarProgreso(EstadoSync::ERROR, "no se pudo publicar end");
		return;
	}
	fijarProgreso(EstadoSync::ESPERANDO_ACK, "esperando ACK");

	TickType_t inicioEspera = xTaskGetTickCount();
	const TickType_t limite = pdMS_TO_TICKS(TIMEOUT_ACK_MS);
	while(true){
		TickType_t transcurrido = xTaskGetTickCount() - inicioEspera;
		if(transcurrido >= limite){
			fijarProgreso(EstadoSync::ERROR, "sin ACK");
			return;
		}
		TickType_t restante = limite - transcurrido;
		AckEntrante ack;
		if(xQueueReceive(colaAcks, &ack, restante) != pdTRUE){
			fijarProgreso(EstadoSync::ERROR, "sin ACK");
			return;
		}
		cJSON* respuesta = cJSON_Parse(ack.texto);
		if(respuesta == nullptr){
			continue;
		}
		cJSON* id = cJSON_GetObjectItemCaseSensitive(respuesta, "match_id");
		if(!cJSON_IsString(id) || strcmp(id->valuestring, matchId) != 0){
			cJSON_Delete(respuesta);
			continue;
		}
		cJSON* estado = cJSON_GetObjectItemCaseSensitive(respuesta, "status");
		if(!cJSON_IsString(estado)){
			cJSON_Delete(respuesta);
			continue;
		}
		if(strcmp(estado->valuestring, "OK") == 0){
			cJSON* bytesAck = cJSON_GetObjectItemCaseSensitive(respuesta, "bytes");
			cJSON* crcAck = cJSON_GetObjectItemCaseSensitive(respuesta, "crc32");
			if(!cJSON_IsNumber(bytesAck) || !cJSON_IsNumber(crcAck) ||
			   (uint32_t)bytesAck->valuedouble != totalBytes || (uint32_t)crcAck->valuedouble != crc){
				cJSON_Delete(respuesta);
				fijarProgreso(EstadoSync::ERROR, "ACK no coincide");
				return;
			}
			cJSON_Delete(respuesta);
			fijarProgreso(EstadoSync::BORRANDO, "borrando");
			if(alm->borrarCombate(matchId)){
				fijarProgreso(EstadoSync::COMPLETO, "sincronizado y borrado");
			}else{
				fijarProgreso(EstadoSync::ERROR, "no se pudo borrar");
			}
			return;
		}
		cJSON* mensaje = cJSON_GetObjectItemCaseSensitive(respuesta, "message");
		fijarProgreso(EstadoSync::ERROR, cJSON_IsString(mensaje) ? mensaje->valuestring : "ACK con error");
		cJSON_Delete(respuesta);
		return;
	}
}

void Sincronizacion::tareaFn(void* arg){
	Sincronizacion* self = (Sincronizacion*)arg;
	char matchId[MATCH_MAX];
	while(true){
		if(xQueueReceive(self->colaSolicitudes, matchId, portMAX_DELAY) == pdTRUE){
			self->activo = true;
			self->ejecutar(matchId);
			self->activo = false;
		}
	}
}
