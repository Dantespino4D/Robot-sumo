#include "ServidorWeb.h"
#include "ConfiguracionRobot.h"
#include "esp_log.h"
#include "esp_system.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
extern const uint8_t robot_html_start[] asm("_binary_robot_html_start");
extern const uint8_t robot_html_end[] asm("_binary_robot_html_end");
extern const uint8_t robot_css_start[] asm("_binary_robot_css_start");
extern const uint8_t robot_css_end[] asm("_binary_robot_css_end");
extern const uint8_t robot_js_start[] asm("_binary_robot_js_start");
extern const uint8_t robot_js_end[] asm("_binary_robot_js_end");
}

#define BANDERA_INICIO (1u << 0)
#define BANDERA_EVASION (1u << 1)
#define BANDERA_STOP (1u << 2)
#define MAX_CLIENTES 2
#define WS_MAX WEB_COMANDO_MAX

static const char* TAG = "web";

ServidorWeb::ServidorWeb(Telemetria* t, RegistroCombate* r, Almacenamiento* a, MaquinaEstados* m, Wifi* w, int _modo, Sincronizacion* _sync):
	servidor(nullptr),
	muxEnvio(nullptr),
	clientes{-1, -1},
	tm(t),
	reg(r),
	alm(a),
	me(m),
	wi(w),
	sync(_sync),
	modo(_modo)
{}

static esp_err_t servir(httpd_req_t* req, const uint8_t* inicio, const uint8_t* fin, const char* tipo){
	size_t len = (size_t)(fin - inicio);
	httpd_resp_set_type(req, tipo);
	httpd_resp_set_hdr(req, "Cache-Control", "no-store");
	return httpd_resp_send(req, (const char*)inicio, len);
}

esp_err_t ServidorWeb::manejadorHttp(httpd_req_t* req){
	if(strcmp(req->uri, "/") == 0 || strcmp(req->uri, "/index.html") == 0){
		return servir(req, robot_html_start, robot_html_end, "text/html");
	}
	if(strcmp(req->uri, "/robot.css") == 0){
		return servir(req, robot_css_start, robot_css_end, "text/css");
	}
	if(strcmp(req->uri, "/robot.js") == 0){
		return servir(req, robot_js_start, robot_js_end, "application/javascript");
	}
	httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no encontrado");
	return ESP_OK;
}

bool ServidorWeb::agregarCliente(int fd){
	portENTER_CRITICAL(&muxClientes);
	for(int i = 0; i < MAX_CLIENTES; i++){
		if(clientes[i] == fd){
			portEXIT_CRITICAL(&muxClientes);
			return false;
		}
	}
	for(int i = 0; i < MAX_CLIENTES; i++){
		if(clientes[i] < 0){
			clientes[i] = fd;
			portEXIT_CRITICAL(&muxClientes);
			return true;
		}
	}
	portEXIT_CRITICAL(&muxClientes);
	return false;
}

void ServidorWeb::quitarCliente(int fd){
	portENTER_CRITICAL(&muxClientes);
	for(int i = 0; i < MAX_CLIENTES; i++){
		if(clientes[i] == fd){
			clientes[i] = -1;
		}
	}
	portEXIT_CRITICAL(&muxClientes);
}

bool ServidorWeb::encolarComando(int fd, const uint8_t* datos, size_t largo){
	if(colaComandos == nullptr || datos == nullptr || largo > WEB_COMANDO_MAX){
		return false;
	}
	ComandoEntrante cmd;
	cmd.fd = fd;
	cmd.largo = (uint16_t)largo;
	memcpy(cmd.texto, datos, largo);
	cmd.texto[largo] = '\0';
	return xQueueSend(colaComandos, &cmd, 0) == pdTRUE;
}

static void leerRequestId(cJSON* raiz, char* destino, size_t largo){
	destino[0] = '\0';
	cJSON* item = cJSON_GetObjectItemCaseSensitive(raiz, "request_id");
	if(cJSON_IsString(item) && item->valuestring != nullptr){
		snprintf(destino, largo, "%s", item->valuestring);
	}else if(cJSON_IsNumber(item)){
		snprintf(destino, largo, "%.0f", item->valuedouble);
	}
}

void ServidorWeb::enviarAck(int fd, const char* requestId, const char* comando, const char* resultado, bool reboot, const int16_t* pwm){
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "ACK");
	if(requestId != nullptr && requestId[0] != '\0'){
		cJSON_AddStringToObject(raiz, "request_id", requestId);
	}
	cJSON_AddStringToObject(raiz, "command", comando != nullptr ? comando : "");
	cJSON_AddStringToObject(raiz, "result", resultado != nullptr ? resultado : "");
	cJSON_AddBoolToObject(raiz, "reboot", reboot);
	if(pwm != nullptr){
		cJSON* objetivos = cJSON_AddArrayToObject(raiz, "pwm_objetivo");
		cJSON_AddItemToArray(objetivos, cJSON_CreateNumber(pwm[0]));
		cJSON_AddItemToArray(objetivos, cJSON_CreateNumber(pwm[1]));
	}
	enviar(raiz, fd);
}

void ServidorWeb::enviarError(int fd, const char* requestId, const char* comando, const char* codigo, const char* campo, const char* mensaje){
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "ERROR");
	if(requestId != nullptr && requestId[0] != '\0'){
		cJSON_AddStringToObject(raiz, "request_id", requestId);
	}
	cJSON_AddStringToObject(raiz, "command", comando != nullptr ? comando : "");
	cJSON_AddStringToObject(raiz, "code", codigo != nullptr ? codigo : "");
	if(campo != nullptr && campo[0] != '\0'){
		cJSON_AddStringToObject(raiz, "field", campo);
	}
	cJSON_AddStringToObject(raiz, "message", mensaje != nullptr ? mensaje : "");
	enviar(raiz, fd);
}

static void limpiarNombre(const char* origen, char* destino, size_t max){
	if(destino == nullptr || max == 0){
		return;
	}
	destino[0] = '\0';
	if(origen == nullptr){
		return;
	}
	while(*origen == ' ' || *origen == '\t'){
		origen++;
	}
	size_t largo = strlen(origen);
	while(largo > 0 && (origen[largo - 1] == ' ' || origen[largo - 1] == '\t')){
		largo--;
	}
	if(largo >= max){
		largo = max - 1;
	}
	memcpy(destino, origen, largo);
	destino[largo] = '\0';
}

static bool leerNombre(cJSON* raiz, char* destino, size_t max){
	cJSON* item = cJSON_GetObjectItemCaseSensitive(raiz, "name");
	if(!cJSON_IsString(item) || item->valuestring == nullptr){
		return false;
	}
	limpiarNombre(item->valuestring, destino, max);
	return destino[0] != '\0';
}

static const char* estadoSyncTexto(uint8_t estado){
	switch((EstadoSync)estado){
		case EstadoSync::IDLE: return "IDLE";
		case EstadoSync::PUBLICANDO: return "PUBLICANDO";
		case EstadoSync::ESPERANDO_ACK: return "ESPERANDO_ACK";
		case EstadoSync::BORRANDO: return "BORRANDO";
		case EstadoSync::COMPLETO: return "COMPLETO";
		case EstadoSync::ERROR: return "ERROR";
	}
	return "IDLE";
}

static const char* codigoPerfil(ResultadoPerfil resultado){
	switch(resultado){
		case ResultadoPerfil::OK: return "OK";
		case ResultadoPerfil::NOMBRE_INVALIDO: return "NOMBRE_INVALIDO";
		case ResultadoPerfil::EXISTE: return "PERFIL_EXISTE";
		case ResultadoPerfil::LLENOS: return "PERFILES_LLENOS";
		case ResultadoPerfil::NO_EXISTE: return "PERFIL_NO_EXISTE";
		case ResultadoPerfil::NVS_ERROR: return "NVS_FALLO";
		case ResultadoPerfil::JSON_GRANDE: return "JSON_GRANDE";
	}
	return "NVS_FALLO";
}

bool ServidorWeb::encolarPerfil(const SolicitudPerfil& solicitud){
	if(colaPerfiles == nullptr){
		return false;
	}
	return xQueueSend(colaPerfiles, &solicitud, 0) == pdTRUE;
}

void ServidorWeb::procesarComando(const ComandoEntrante& cmd){
	cJSON* raiz = cJSON_Parse(cmd.texto);
	if(raiz == nullptr){
		enviarError(cmd.fd, "", "", "JSON_INVALIDO", "", "no se pudo interpretar");
		return;
	}
	char requestId[32];
	leerRequestId(raiz, requestId, sizeof(requestId));
	cJSON* tipo = cJSON_GetObjectItemCaseSensitive(raiz, "type");
	if(!cJSON_IsString(tipo) || tipo->valuestring == nullptr){
		enviarError(cmd.fd, requestId, "", "TIPO_INVALIDO", "type", "se esperaba texto");
		cJSON_Delete(raiz);
		return;
	}
	const char* comando = tipo->valuestring;
	if(strcmp(comando, "ESTOP") == 0){
		if(me != nullptr){
			me->setEstop(true);
		}
		vTaskDelay(pdMS_TO_TICKS(15));
		int16_t pwm[2] = {0, 0};
		if(me != nullptr){
			pwm[0] = me->getPwmObjetivo(0);
			pwm[1] = me->getPwmObjetivo(1);
		}
		enviarAck(cmd.fd, requestId, comando, "ESTOP_ACTIVO", false, pwm);
	}else if(strcmp(comando, "RESUME") == 0){
		if(me != nullptr){
			me->setEstop(false);
		}
		enviarAck(cmd.fd, requestId, comando, "RESUME_APLICADO", false);
	}else if(strcmp(comando, "GET_CONFIG") == 0){
		enviarConfig(cmd.fd, requestId);
	}else if(strcmp(comando, "SET_CONFIG") == 0){
		if(me != nullptr && !me->getEstop()){
			enviarError(cmd.fd, requestId, comando, "ROBOT_ACTIVO", "", "activa STOP antes de guardar");
			cJSON_Delete(raiz);
			return;
		}
		cJSON* payload = cJSON_GetObjectItemCaseSensitive(raiz, "payload");
		ConfiguracionSolicitud solicitud;
		solicitud.fd = cmd.fd;
		snprintf(solicitud.requestId, sizeof(solicitud.requestId), "%s", requestId);
		ConfiguracionResultado resultado = configuracionValidar(payload, &solicitud);
		if(!resultado.ok){
			enviarError(cmd.fd, requestId, comando, resultado.codigo, resultado.campo, resultado.mensaje);
		}else if(colaConfig == nullptr || xQueueSend(colaConfig, &solicitud, 0) != pdTRUE){
			enviarError(cmd.fd, requestId, comando, "OCUPADO", "", "ya hay una configuracion pendiente");
		}
	}else if(strcmp(comando, "LIST_PROFILES") == 0){
		SolicitudPerfil solicitud;
		solicitud.fd = cmd.fd;
		snprintf(solicitud.requestId, sizeof(solicitud.requestId), "%s", requestId);
		solicitud.tipo = PERFIL_LISTAR;
		if(!encolarPerfil(solicitud)){
			enviarError(cmd.fd, requestId, comando, "OCUPADO", "", "cola de perfiles llena");
		}
	}else if(strcmp(comando, "SAVE_PROFILE") == 0){
		if(me == nullptr || !me->getEstop()){
			enviarError(cmd.fd, requestId, comando, "ROBOT_ACTIVO", "", "activa STOP antes de guardar");
			cJSON_Delete(raiz);
			return;
		}
		char nombre[GestorPerfiles::NOMBRE_MAX + 1];
		if(!leerNombre(raiz, nombre, sizeof(nombre))){
			enviarError(cmd.fd, requestId, comando, "NOMBRE_INVALIDO", "name", "nombre vacio");
		}else{
			cJSON* payload = cJSON_GetObjectItemCaseSensitive(raiz, "payload");
			ConfiguracionSolicitud configuracion;
			ConfiguracionResultado resultado = configuracionValidar(payload, &configuracion);
			if(!resultado.ok){
				enviarError(cmd.fd, requestId, comando, resultado.codigo, resultado.campo, resultado.mensaje);
			}else if((configuracion.mascara & CFG_MASCARA_PERFIL) != CFG_MASCARA_PERFIL){
				enviarError(cmd.fd, requestId, comando, "PERFIL_INCOMPLETO", "payload", "faltan campos de configuracion");
			}else{
				SolicitudPerfil solicitud;
				solicitud.fd = cmd.fd;
				snprintf(solicitud.requestId, sizeof(solicitud.requestId), "%s", requestId);
				solicitud.tipo = PERFIL_GUARDAR;
				memcpy(solicitud.nombre, nombre, sizeof(nombre));
				if(!configuracionSerializarPerfil(configuracion.valores, solicitud.json, sizeof(solicitud.json))){
					enviarError(cmd.fd, requestId, comando, "JSON_GRANDE", "", "perfil demasiado grande");
				}else if(!encolarPerfil(solicitud)){
					enviarError(cmd.fd, requestId, comando, "OCUPADO", "", "cola de perfiles llena");
				}
			}
		}
	}else if(strcmp(comando, "LOAD_PROFILE") == 0){
		char nombre[GestorPerfiles::NOMBRE_MAX + 1];
		if(!leerNombre(raiz, nombre, sizeof(nombre))){
			enviarError(cmd.fd, requestId, comando, "NOMBRE_INVALIDO", "name", "nombre vacio");
		}else{
			SolicitudPerfil solicitud;
			solicitud.fd = cmd.fd;
			snprintf(solicitud.requestId, sizeof(solicitud.requestId), "%s", requestId);
			solicitud.tipo = PERFIL_CARGAR;
			memcpy(solicitud.nombre, nombre, sizeof(nombre));
			if(!encolarPerfil(solicitud)){
				enviarError(cmd.fd, requestId, comando, "OCUPADO", "", "cola de perfiles llena");
			}
		}
	}else if(strcmp(comando, "DELETE_PROFILE") == 0){
		if(me == nullptr || !me->getEstop()){
			enviarError(cmd.fd, requestId, comando, "ROBOT_ACTIVO", "", "activa STOP antes de borrar");
			cJSON_Delete(raiz);
			return;
		}
		char nombre[GestorPerfiles::NOMBRE_MAX + 1];
		if(!leerNombre(raiz, nombre, sizeof(nombre))){
			enviarError(cmd.fd, requestId, comando, "NOMBRE_INVALIDO", "name", "nombre vacio");
		}else{
			SolicitudPerfil solicitud;
			solicitud.fd = cmd.fd;
			snprintf(solicitud.requestId, sizeof(solicitud.requestId), "%s", requestId);
			solicitud.tipo = PERFIL_BORRAR;
			memcpy(solicitud.nombre, nombre, sizeof(nombre));
			if(!encolarPerfil(solicitud)){
				enviarError(cmd.fd, requestId, comando, "OCUPADO", "", "cola de perfiles llena");
			}
		}
	}else if(strcmp(comando, "LIST_MATCHES") == 0){
		enviarMatchList(cmd.fd);
	}else if(strcmp(comando, "SYNC_START") == 0){
		if(me == nullptr || !me->getEstop()){
			enviarError(cmd.fd, requestId, comando, "ROBOT_ACTIVO", "", "activa STOP antes de sincronizar");
			cJSON_Delete(raiz);
			return;
		}
		if(sync == nullptr || !sync->mqttConectado()){
			enviarError(cmd.fd, requestId, comando, "SIN_MQTT", "", "MQTT sin conexion");
		}else if(sync->ocupado()){
			enviarError(cmd.fd, requestId, comando, "OCUPADO", "", "ya hay una sincronizacion en curso");
		}else{
			cJSON* match = cJSON_GetObjectItemCaseSensitive(raiz, "match_id");
			if(!cJSON_IsString(match) || match->valuestring == nullptr){
				enviarError(cmd.fd, requestId, comando, "MATCH_INVALIDO", "match_id", "se esperaba el nombre del combate");
			}else{
				CombateArchivo archivo;
				if(alm == nullptr || !alm->abrirCombate(match->valuestring, &archivo)){
					enviarError(cmd.fd, requestId, comando, "COMBATE_NO_EXISTE", "match_id", "combate no encontrado");
				}else{
					alm->cerrarCombate(&archivo);
					if(!sync->solicitar(match->valuestring)){
						enviarError(cmd.fd, requestId, comando, "OCUPADO", "", "no se pudo iniciar la sincronizacion");
					}else{
						enviarAck(cmd.fd, requestId, comando, "SYNC_INICIADA", false);
					}
				}
			}
		}
	}else{
		enviarError(cmd.fd, requestId, comando, "COMANDO_DESCONOCIDO", "type", "orden no reconocida");
	}
	cJSON_Delete(raiz);
}

void ServidorWeb::tareaComandosFn(void* arg){
	ServidorWeb* self = (ServidorWeb*)arg;
	ComandoEntrante cmd;
	while(true){
		if(xQueueReceive(self->colaComandos, &cmd, portMAX_DELAY) == pdTRUE){
			self->procesarComando(cmd);
		}
	}
}

void ServidorWeb::tareaConfigFn(void* arg){
	ServidorWeb* self = (ServidorWeb*)arg;
	ConfiguracionSolicitud solicitud;
	while(true){
		if(xQueueReceive(self->colaConfig, &solicitud, portMAX_DELAY) != pdTRUE){
			continue;
		}
		if(configuracionGuardar(solicitud)){
			self->enviarAck(solicitud.fd, solicitud.requestId, "SET_CONFIG", "OK", true);
			vTaskDelay(pdMS_TO_TICKS(900));
			esp_restart();
		}else{
			self->enviarError(solicitud.fd, solicitud.requestId, "SET_CONFIG", "NVS_FALLO", "", "no se pudo persistir");
		}
	}
}

void ServidorWeb::tareaPerfilesFn(void* arg){
	ServidorWeb* self = (ServidorWeb*)arg;
	SolicitudPerfil solicitud;
	while(true){
		if(xQueueReceive(self->colaPerfiles, &solicitud, portMAX_DELAY) != pdTRUE){
			continue;
		}
		if(solicitud.tipo == PERFIL_LISTAR){
			self->enviarListaPerfiles(solicitud.fd, solicitud.requestId);
		}else if(solicitud.tipo == PERFIL_GUARDAR){
			ResultadoPerfil resultado = self->perfiles.guardar(solicitud.nombre, solicitud.json);
			if(resultado == ResultadoPerfil::OK){
				self->enviarAck(solicitud.fd, solicitud.requestId, "SAVE_PROFILE", "PERFIL_GUARDADO", false);
				self->enviarListaPerfiles(solicitud.fd, solicitud.requestId);
			}else{
				self->enviarError(solicitud.fd, solicitud.requestId, "SAVE_PROFILE", codigoPerfil(resultado), "", "no se pudo guardar el perfil");
			}
		}else if(solicitud.tipo == PERFIL_CARGAR){
			char json[GestorPerfiles::JSON_MAX];
			ResultadoPerfil resultado = self->perfiles.cargar(solicitud.nombre, json, sizeof(json));
			if(resultado == ResultadoPerfil::OK){
				self->enviarPerfil(solicitud.fd, solicitud.requestId, solicitud.nombre, json);
			}else{
				self->enviarError(solicitud.fd, solicitud.requestId, "LOAD_PROFILE", codigoPerfil(resultado), "", "no se pudo cargar el perfil");
			}
		}else if(solicitud.tipo == PERFIL_BORRAR){
			ResultadoPerfil resultado = self->perfiles.borrar(solicitud.nombre);
			if(resultado == ResultadoPerfil::OK){
				self->enviarAck(solicitud.fd, solicitud.requestId, "DELETE_PROFILE", "PERFIL_ELIMINADO", false);
				self->enviarListaPerfiles(solicitud.fd, solicitud.requestId);
			}else{
				self->enviarError(solicitud.fd, solicitud.requestId, "DELETE_PROFILE", codigoPerfil(resultado), "", "no se pudo borrar el perfil");
			}
		}
	}
}

void ServidorWeb::enviarListaPerfiles(int fd, const char* requestId){
	char nombres[GestorPerfiles::MAX][GestorPerfiles::NOMBRE_MAX + 1];
	int cantidad = perfiles.listar(nombres, GestorPerfiles::MAX);
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "PROFILE_LIST");
	if(requestId != nullptr && requestId[0] != '\0'){
		cJSON_AddStringToObject(raiz, "request_id", requestId);
	}
	cJSON_AddNumberToObject(raiz, "capacity", perfiles.capacidad());
	cJSON_AddNumberToObject(raiz, "count", cantidad);
	cJSON* lista = cJSON_AddArrayToObject(raiz, "names");
	for(int i = 0; i < cantidad; i++){
		cJSON_AddItemToArray(lista, cJSON_CreateString(nombres[i]));
	}
	enviar(raiz, fd);
}

void ServidorWeb::enviarPerfil(int fd, const char* requestId, const char* nombre, const char* json){
	cJSON* config = cJSON_Parse(json);
	if(config == nullptr){
		enviarError(fd, requestId, "LOAD_PROFILE", "NVS_FALLO", "", "perfil corrupto");
		return;
	}
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		cJSON_Delete(config);
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "PROFILE_SNAPSHOT");
	if(requestId != nullptr && requestId[0] != '\0'){
		cJSON_AddStringToObject(raiz, "request_id", requestId);
	}
	cJSON_AddStringToObject(raiz, "name", nombre);
	cJSON_AddItemToObject(raiz, "config", config);
	enviar(raiz, fd);
}

void ServidorWeb::enviar(cJSON* raiz, int fd){
	if(raiz == nullptr){
		return;
	}
	char* texto = cJSON_PrintUnformatted(raiz);
	cJSON_Delete(raiz);
	if(texto == nullptr){
		return;
	}
	httpd_ws_frame_t marco = {};
	marco.type = HTTPD_WS_TYPE_TEXT;
	marco.payload = (uint8_t*)texto;
	marco.len = strlen(texto);
	if(muxEnvio != nullptr && xSemaphoreTake(muxEnvio, pdMS_TO_TICKS(1000)) == pdTRUE){
		if(httpd_ws_send_frame_async(servidor, fd, &marco) != ESP_OK){
			quitarCliente(fd);
		}
		xSemaphoreGive(muxEnvio);
	}else{
		quitarCliente(fd);
	}
	free(texto);
}

esp_err_t ServidorWeb::manejadorWs(httpd_req_t* req){
	ServidorWeb* self = (ServidorWeb*)req->user_ctx;
	int fd = httpd_req_to_sockfd(req);

	if(req->method == HTTP_GET){
		self->agregarCliente(fd);
		self->enviarHello(fd);
		self->enviarConfig(fd);
		return ESP_OK;
	}

	httpd_ws_frame_t marco = {};
	esp_err_t err = httpd_ws_recv_frame(req, &marco, 0);
	if(err != ESP_OK){
		self->quitarCliente(fd);
		return err;
	}
	if(marco.type == HTTPD_WS_TYPE_CLOSE){
		self->quitarCliente(fd);
		return ESP_OK;
	}
	if(marco.len == 0){
		return ESP_OK;
	}
	if(marco.len > WS_MAX){
		self->enviarError(fd, "", "", "TRAMA_GRANDE", "", "maximo 1024 bytes");
		self->quitarCliente(fd);
		return ESP_FAIL;
	}

	uint8_t buffer[WS_MAX];
	marco.payload = buffer;
	err = httpd_ws_recv_frame(req, &marco, marco.len);
	if(err != ESP_OK){
		self->quitarCliente(fd);
		return err;
	}
	if(marco.type != HTTPD_WS_TYPE_TEXT){
		return ESP_OK;
	}
	if(!self->encolarComando(fd, buffer, marco.len)){
		self->enviarError(fd, "", "", "COLA_LLENA", "", "demasiadas ordenes pendientes");
	}
	return ESP_OK;
}

void ServidorWeb::begin(){
	httpd_config_t conf = HTTPD_DEFAULT_CONFIG();
	conf.max_uri_handlers = 8;
	conf.max_open_sockets = 7;
	conf.lru_purge_enable = true;
	conf.stack_size = 8192;
	conf.send_wait_timeout = 2;

	if(httpd_start(&servidor, &conf) != ESP_OK){
		ESP_LOGE(TAG, "no se pudo iniciar el servidor web");
		servidor = nullptr;
		return;
	}
	muxEnvio = xSemaphoreCreateMutex();
	if(!perfiles.begin()){
		ESP_LOGE(TAG, "no se pudo cargar el indice de perfiles");
	}

	colaComandos = xQueueCreateStatic(WEB_COLA_COMANDOS, sizeof(ComandoEntrante), storageColaComandos, &tcbColaComandos);
	colaConfig = xQueueCreateStatic(WEB_COLA_CONFIG, sizeof(ConfiguracionSolicitud), storageColaConfig, &tcbColaConfig);
	colaPerfiles = xQueueCreateStatic(WEB_COLA_PERFILES, sizeof(SolicitudPerfil), storageColaPerfiles, &tcbColaPerfiles);
	if(colaComandos == nullptr || colaConfig == nullptr || colaPerfiles == nullptr){
		ESP_LOGE(TAG, "no se pudieron crear las colas de comandos");
	}else{
		tareaComandos = xTaskCreateStaticPinnedToCore(ServidorWeb::tareaComandosFn, "comandosWeb", sizeof(stackComandos), this, 3, stackComandos, &tcbTareaComandos, 0);
		tareaConfig = xTaskCreateStaticPinnedToCore(ServidorWeb::tareaConfigFn, "configWeb", sizeof(stackConfig), this, 1, stackConfig, &tcbTareaConfig, 0);
		tareaPerfiles = xTaskCreateStaticPinnedToCore(ServidorWeb::tareaPerfilesFn, "perfilesWeb", sizeof(stackPerfiles), this, 1, stackPerfiles, &tcbTareaPerfiles, 0);
	}

	httpd_uri_t raiz = {};
	raiz.uri = "/";
	raiz.method = HTTP_GET;
	raiz.handler = ServidorWeb::manejadorHttp;
	raiz.user_ctx = this;
	httpd_register_uri_handler(servidor, &raiz);

	httpd_uri_t indice = raiz;
	indice.uri = "/index.html";
	httpd_register_uri_handler(servidor, &indice);

	httpd_uri_t css = raiz;
	css.uri = "/robot.css";
	httpd_register_uri_handler(servidor, &css);

	httpd_uri_t js = raiz;
	js.uri = "/robot.js";
	httpd_register_uri_handler(servidor, &js);

	httpd_uri_t ws = {};
	ws.uri = "/ws";
	ws.method = HTTP_GET;
	ws.handler = ServidorWeb::manejadorWs;
	ws.user_ctx = this;
	ws.is_websocket = true;
	httpd_register_uri_handler(servidor, &ws);

	ESP_LOGI(TAG, "servidor web en http://192.168.4.1/");
}

void ServidorWeb::enviarHello(int fd){
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "HELLO");
	cJSON_AddNumberToObject(raiz, "protocol", 1);
	cJSON_AddNumberToObject(raiz, "mode", modo);
	cJSON_AddNumberToObject(raiz, "fsm_state", me ? me->getEstado() : 0);
	cJSON_AddBoolToObject(raiz, "estop", me ? me->getEstop() : false);

	cJSON* grab = cJSON_AddObjectToObject(raiz, "recording");
	cJSON_AddBoolToObject(grab, "active", reg ? reg->getActivo() : false);
	cJSON_AddNumberToObject(grab, "samples", reg ? reg->getEscritos() : 0);
	cJSON_AddBoolToObject(grab, "overflow", reg ? reg->getOverflow() : false);

	uint32_t total = alm ? alm->espacioTotal() : 0;
	uint32_t libre = alm ? alm->espacioLibre() : 0;
	cJSON* storage = cJSON_AddObjectToObject(raiz, "storage");
	cJSON_AddNumberToObject(storage, "used_bytes", total > libre ? total - libre : 0);
	cJSON_AddNumberToObject(storage, "total_bytes", total);
	cJSON_AddNumberToObject(storage, "matches", alm ? alm->listarCombates() : 0);

	cJSON* mqtt = cJSON_AddObjectToObject(raiz, "mqtt");
	bool sta = wi ? wi->getStaConectado() : false;
	bool mqttConectado = sync ? sync->mqttConectado() : false;
	int estadoSync = sync ? sync->getProgreso().estado : (int)EstadoSync::IDLE;
	cJSON_AddBoolToObject(mqtt, "sta_connected", sta);
	cJSON_AddBoolToObject(mqtt, "connected", mqttConectado);
	cJSON_AddStringToObject(mqtt, "sync_state", estadoSyncTexto((uint8_t)estadoSync));

	enviar(raiz, fd);
}

void ServidorWeb::enviarConfig(int fd, const char* requestId){
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "CONFIG_SNAPSHOT");
	if(requestId != nullptr && requestId[0] != '\0'){
		cJSON_AddStringToObject(raiz, "request_id", requestId);
	}
	configuracionPublicarSnapshot(raiz);

	enviar(raiz, fd);
}

void ServidorWeb::enviarMatchList(int fd){
	if(alm == nullptr){
		return;
	}
	CombateInfo info[8];
	int total = alm->listar(info, 8);
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "MATCH_LIST");
	cJSON_AddNumberToObject(raiz, "count", total);
	cJSON* lista = cJSON_AddArrayToObject(raiz, "matches");
	int guardados = total < 8 ? total : 8;
	for(int i = 0; i < guardados; i++){
		cJSON* combate = cJSON_CreateObject();
		cJSON_AddStringToObject(combate, "name", info[i].nombre);
		cJSON_AddNumberToObject(combate, "bytes", info[i].bytes);
		cJSON_AddNumberToObject(combate, "samples", info[i].muestras);
		cJSON_AddNumberToObject(combate, "uptime0_ms", info[i].uptime0_ms);
		cJSON_AddNumberToObject(combate, "result", info[i].resultado);
		cJSON_AddItemToArray(lista, combate);
	}
	enviar(raiz, fd);
}

void ServidorWeb::enviarSyncProgress(int fd){
	if(sync == nullptr){
		return;
	}
	ProgresoSync progreso = sync->getProgreso();
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "SYNC_PROGRESS");
	cJSON_AddStringToObject(raiz, "match_id", progreso.matchId);
	cJSON_AddStringToObject(raiz, "state", estadoSyncTexto(progreso.estado));
	cJSON_AddNumberToObject(raiz, "chunks_sent", progreso.chunksEnviados);
	cJSON_AddNumberToObject(raiz, "chunks_total", progreso.chunksTotal);
	cJSON_AddNumberToObject(raiz, "bytes_sent", progreso.bytesEnviados);
	cJSON_AddNumberToObject(raiz, "bytes_total", progreso.bytesTotal);
	cJSON_AddStringToObject(raiz, "message", progreso.mensaje);
	enviar(raiz, fd);
}

void ServidorWeb::enviarMqttStatus(int fd){
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "MQTT_STATUS");
	cJSON_AddBoolToObject(raiz, "connected", sync ? sync->mqttConectado() : false);
	cJSON_AddBoolToObject(raiz, "sta_connected", wi ? wi->getStaConectado() : false);
	cJSON_AddStringToObject(raiz, "sync_state", estadoSyncTexto(sync ? sync->getProgreso().estado : (uint8_t)EstadoSync::IDLE));
	enviar(raiz, fd);
}

void ServidorWeb::enviarTelemetria(int fd){
	if(tm == nullptr){
		return;
	}
	Datos d = tm->getDatos();

	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return;
	}
	cJSON_AddStringToObject(raiz, "type", "TELEMETRY");
	cJSON_AddNumberToObject(raiz, "seq", d.seq);
	cJSON_AddNumberToObject(raiz, "timestamp_ms", d.tiempo);

	cJSON* fsm = cJSON_AddObjectToObject(raiz, "fsm");
	cJSON_AddNumberToObject(fsm, "state", d.estado);
	cJSON_AddNumberToObject(fsm, "strategy", d.estrategia);
	cJSON_AddNumberToObject(fsm, "cycle_us", d.ciclo);
	cJSON_AddBoolToObject(fsm, "started", (d.banderas & BANDERA_INICIO) != 0);
	cJSON_AddBoolToObject(fsm, "estop", (d.banderas & BANDERA_STOP) != 0);
	cJSON_AddBoolToObject(fsm, "evasion", (d.banderas & BANDERA_EVASION) != 0);

	cJSON* motores = cJSON_AddObjectToObject(raiz, "motors");
	cJSON_AddNumberToObject(motores, "target_left", d.pwm[0]);
	cJSON_AddNumberToObject(motores, "target_right", d.pwm[1]);
	cJSON_AddNullToObject(motores, "stall_left");
	cJSON_AddNullToObject(motores, "stall_right");

	cJSON* tof = cJSON_AddObjectToObject(raiz, "tof");
	cJSON* dist = cJSON_AddArrayToObject(tof, "distance_mm");
	cJSON* est = cJSON_AddArrayToObject(tof, "status");
	cJSON* senal = cJSON_AddArrayToObject(tof, "signal_raw");
	cJSON* amb = cJSON_AddArrayToObject(tof, "ambient_raw");
	for(int i = 0; i < 6; i++){
		cJSON_AddItemToArray(dist, cJSON_CreateNumber(d.ToF[i]));
		cJSON_AddItemToArray(est, cJSON_CreateNumber(d.estadoToF[i]));
		cJSON_AddItemToArray(senal, cJSON_CreateNumber(d.señalToF[i]));
		cJSON_AddItemToArray(amb, cJSON_CreateNumber(d.ambienteToF[i]));
	}

	cJSON* tcrt = cJSON_AddObjectToObject(raiz, "tcrt");
	cJSON* raw = cJSON_AddArrayToObject(tcrt, "raw");
	cJSON* blanco = cJSON_AddArrayToObject(tcrt, "line_white");
	for(int i = 0; i < 4; i++){
		cJSON_AddItemToArray(raw, cJSON_CreateNumber(d.Tcrt[i]));
		cJSON_AddItemToArray(blanco, cJSON_CreateBool(d.Tcrt[i] != 0));
	}

	cJSON* drv = cJSON_AddArrayToObject(raiz, "drv_raw");
	for(int i = 0; i < 4; i++){
		cJSON_AddItemToArray(drv, cJSON_CreateNumber(d.drv[i]));
	}

	cJSON* bateria = cJSON_AddObjectToObject(raiz, "battery");
	cJSON_AddNumberToObject(bateria, "raw", d.bateria);
	cJSON_AddNumberToObject(bateria, "mv", d.bateria_mv);

	cJSON* sistema = cJSON_AddObjectToObject(raiz, "system");
	cJSON_AddNumberToObject(sistema, "rssi_dbm", d.wifi);
	cJSON_AddNumberToObject(sistema, "heap_bytes", d.heap);
	cJSON_AddNumberToObject(sistema, "uptime_ms", d.tiempo);

	cJSON* grab = cJSON_AddObjectToObject(raiz, "recording");
	cJSON_AddBoolToObject(grab, "active", reg ? reg->getActivo() : false);
	cJSON_AddNumberToObject(grab, "samples", reg ? reg->getEscritos() : 0);
	cJSON_AddNumberToObject(grab, "dropped", 0);
	cJSON_AddBoolToObject(grab, "overflow", reg ? reg->getOverflow() : false);

	enviar(raiz, fd);
}

void ServidorWeb::difundir(){
	if(servidor == nullptr){
		return;
	}
	static TickType_t ultimoEstado = 0;
	TickType_t ahora = xTaskGetTickCount();
	bool enviarEstado = (ahora - ultimoEstado) >= pdMS_TO_TICKS(500);
	if(enviarEstado){
		ultimoEstado = ahora;
	}

	size_t cantidad = MAX_CLIENTES + 5;
	int fds[MAX_CLIENTES + 5];
	if(httpd_get_client_list(servidor, &cantidad, fds) != ESP_OK){
		return;
	}
	for(size_t i = 0; i < cantidad; i++){
		int fd = fds[i];
		if(httpd_ws_get_fd_info(servidor, fd) != HTTPD_WS_CLIENT_WEBSOCKET){
			continue;
		}
		if(agregarCliente(fd)){
			enviarHello(fd);
			enviarConfig(fd);
			enviarMatchList(fd);
			enviarMqttStatus(fd);
			enviarSyncProgress(fd);
		}
		enviarTelemetria(fd);
		if(enviarEstado){
			enviarMqttStatus(fd);
			enviarSyncProgress(fd);
		}
	}
}
