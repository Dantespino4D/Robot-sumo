#include "ConfiguracionRobot.h"
#include "Nvs.h"
#include "configuracion.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static ConfiguracionResultado fallo(const char* codigo, const char* campo, const char* mensaje){
	ConfiguracionResultado r;
	r.ok = false;
	snprintf(r.codigo, sizeof(r.codigo), "%s", codigo != nullptr ? codigo : "");
	snprintf(r.campo, sizeof(r.campo), "%s", campo != nullptr ? campo : "");
	snprintf(r.mensaje, sizeof(r.mensaje), "%s", mensaje != nullptr ? mensaje : "");
	return r;
}

static bool verificarClaves(cJSON* obj, const char* const* permitidas, size_t cantidad, const char* prefijo, ConfiguracionResultado* res){
	for(cJSON* it = obj->child; it != nullptr; it = it->next){
		if(it->string == nullptr){
			continue;
		}
		bool permitida = false;
		for(size_t i = 0; i < cantidad; i++){
			if(strcmp(it->string, permitidas[i]) == 0){
				permitida = true;
				break;
			}
		}
		if(!permitida){
			char campo[64];
			snprintf(campo, sizeof(campo), "%s.%s", prefijo, it->string);
			*res = fallo("CLAVE_DESCONOCIDA", campo, "clave no reconocida");
			return false;
		}
	}
	return true;
}

static int leerEntero(cJSON* grupo, const char* clave, int minimo, int maximo, int* destino, const char* prefijo, ConfiguracionResultado* res){
	cJSON* item = cJSON_GetObjectItemCaseSensitive(grupo, clave);
	if(item == nullptr){
		return 0;
	}
	char campo[64];
	snprintf(campo, sizeof(campo), "%s.%s", prefijo, clave);
	if(!cJSON_IsNumber(item) || item->valuedouble != (double)item->valueint){
		*res = fallo("TIPO_INVALIDO", campo, "se esperaba un entero");
		return -1;
	}
	int valor = item->valueint;
	if(valor < minimo || valor > maximo){
		char mensaje[48];
		snprintf(mensaje, sizeof(mensaje), "rango %d..%d", minimo, maximo);
		*res = fallo("FUERA_DE_RANGO", campo, mensaje);
		return -1;
	}
	*destino = valor;
	return 1;
}

static int leerMotor(cJSON* motores, const char* nombre, int* izq, int* der, uint32_t* mascara, uint32_t bitIzq, uint32_t bitDer, ConfiguracionResultado* res){
	cJSON* grupo = cJSON_GetObjectItemCaseSensitive(motores, nombre);
	if(grupo == nullptr){
		return 0;
	}
	char prefijo[48];
	snprintf(prefijo, sizeof(prefijo), "payload.motores.%s", nombre);
	if(!cJSON_IsObject(grupo)){
		*res = fallo("TIPO_INVALIDO", prefijo, "se esperaba un objeto");
		return -1;
	}
	static const char* const claves[] = {"izq", "der"};
	if(!verificarClaves(grupo, claves, 2, prefijo, res)){
		return -1;
	}
	int estadoIzq = leerEntero(grupo, "izq", -1023, 1023, izq, prefijo, res);
	if(estadoIzq < 0){
		return -1;
	}
	int estadoDer = leerEntero(grupo, "der", -1023, 1023, der, prefijo, res);
	if(estadoDer < 0){
		return -1;
	}
	if(estadoIzq != 0){
		*mascara |= bitIzq;
	}
	if(estadoDer != 0){
		*mascara |= bitDer;
	}
	return (estadoIzq != 0 || estadoDer != 0) ? 1 : 0;
}

ConfiguracionResultado configuracionValidar(cJSON* payload, ConfiguracionSolicitud* salida){
	ConfiguracionResultado res;
	if(payload == nullptr || !cJSON_IsObject(payload)){
		return fallo("PAYLOAD_INVALIDO", "payload", "se esperaba un objeto");
	}

	static const char* const grupos[] = {"motores", "tiempos", "sensores", "sistema"};
	if(!verificarClaves(payload, grupos, 4, "payload", &res)){
		return res;
	}

	cJSON* motores = cJSON_GetObjectItemCaseSensitive(payload, "motores");
	if(motores != nullptr){
		if(!cJSON_IsObject(motores)){
			return fallo("TIPO_INVALIDO", "payload.motores", "se esperaba un objeto");
		}
		static const char* const claves[] = {"normal", "ataque", "pronunciado", "maximo", "giro"};
		if(!verificarClaves(motores, claves, 5, "payload.motores", &res)){
			return res;
		}
		int estado = leerMotor(motores, "normal", &salida->valores.normalI, &salida->valores.normalD, &salida->mascara, CFG_MOTOR_NORMAL_I, CFG_MOTOR_NORMAL_D, &res);
		if(estado < 0){
			return res;
		}
		estado = leerMotor(motores, "ataque", &salida->valores.ataqueI, &salida->valores.ataqueD, &salida->mascara, CFG_MOTOR_ATAQUE_I, CFG_MOTOR_ATAQUE_D, &res);
		if(estado < 0){
			return res;
		}
		estado = leerMotor(motores, "pronunciado", &salida->valores.pronI, &salida->valores.pronD, &salida->mascara, CFG_MOTOR_PRON_I, CFG_MOTOR_PRON_D, &res);
		if(estado < 0){
			return res;
		}
		estado = leerMotor(motores, "maximo", &salida->valores.maxI, &salida->valores.maxD, &salida->mascara, CFG_MOTOR_MAX_I, CFG_MOTOR_MAX_D, &res);
		if(estado < 0){
			return res;
		}
		estado = leerMotor(motores, "giro", &salida->valores.giroI, &salida->valores.giroD, &salida->mascara, CFG_MOTOR_GIRO_I, CFG_MOTOR_GIRO_D, &res);
		if(estado < 0){
			return res;
		}
	}

	cJSON* tiempos = cJSON_GetObjectItemCaseSensitive(payload, "tiempos");
	if(tiempos != nullptr){
		if(!cJSON_IsObject(tiempos)){
			return fallo("TIPO_INVALIDO", "payload.tiempos", "se esperaba un objeto");
		}
		static const char* const claves[] = {"tof_corto_plazo", "tof_largo_plazo", "retroceso", "recta_star", "giro_star"};
		if(!verificarClaves(tiempos, claves, 5, "payload.tiempos", &res)){
			return res;
		}
		struct Tiempo {
			const char* clave;
			int minimo;
			int maximo;
			int* destino;
			uint32_t bit;
		};
		Tiempo items[] = {
			{"tof_corto_plazo", 0, 5000, &salida->valores.tiempoCorto, CFG_TIEMPO_CORTO},
			{"tof_largo_plazo", 0, 20000, &salida->valores.tiempoLargo, CFG_TIEMPO_LARGO},
			{"retroceso", 100, 1500, &salida->valores.tiempoRetro, CFG_TIEMPO_RETRO},
			{"recta_star", 0, 20000, &salida->valores.tiempoRecta, CFG_TIEMPO_RECTA},
			{"giro_star", 0, 20000, &salida->valores.tiempoGiro, CFG_TIEMPO_GIRO},
		};
		for(const Tiempo& item : items){
			int estado = leerEntero(tiempos, item.clave, item.minimo, item.maximo, item.destino, "payload.tiempos", &res);
			if(estado < 0){
				return res;
			}
			if(estado != 0){
				salida->mascara |= item.bit;
			}
		}
	}

	cJSON* sensores = cJSON_GetObjectItemCaseSensitive(payload, "sensores");
	if(sensores != nullptr){
		if(!cJSON_IsObject(sensores)){
			return fallo("TIPO_INVALIDO", "payload.sensores", "se esperaba un objeto");
		}
		static const char* const claves[] = {"dist_max_mm", "umbral_color"};
		if(!verificarClaves(sensores, claves, 2, "payload.sensores", &res)){
			return res;
		}
		int estado = leerEntero(sensores, "dist_max_mm", 100, 4000, &salida->valores.distMax, "payload.sensores", &res);
		if(estado < 0){
			return res;
		}
		if(estado != 0){
			salida->mascara |= CFG_SENSOR_DIST_MAX;
		}
		estado = leerEntero(sensores, "umbral_color", 0, 4095, &salida->valores.umbral, "payload.sensores", &res);
		if(estado < 0){
			return res;
		}
		if(estado != 0){
			salida->mascara |= CFG_SENSOR_UMBRAL;
		}
	}

	cJSON* sistema = cJSON_GetObjectItemCaseSensitive(payload, "sistema");
	if(sistema != nullptr){
		if(!cJSON_IsObject(sistema)){
			return fallo("TIPO_INVALIDO", "payload.sistema", "se esperaba un objeto");
		}
		static const char* const claves[] = {"modo", "monitor", "estrategia"};
		if(!verificarClaves(sistema, claves, 3, "payload.sistema", &res)){
			return res;
		}
		int estado = leerEntero(sistema, "modo", 0, 1, &salida->valores.modo, "payload.sistema", &res);
		if(estado < 0){
			return res;
		}
		if(estado != 0){
			salida->mascara |= CFG_SISTEMA_MODO;
		}
		estado = leerEntero(sistema, "monitor", 0, 3, &salida->valores.monitor, "payload.sistema", &res);
		if(estado < 0){
			return res;
		}
		if(estado != 0){
			salida->mascara |= CFG_SISTEMA_MONITOR;
		}
		estado = leerEntero(sistema, "estrategia", 0, 1, &salida->valores.estrategia, "payload.sistema", &res);
		if(estado < 0){
			return res;
		}
		if(estado != 0){
			salida->mascara |= CFG_SISTEMA_ESTRATEGIA;
		}
	}

	if(salida->mascara == 0){
		return fallo("SIN_CAMBIOS", "", "no se envio ningun campo");
	}
	return res;
}

static bool guardarVerificar(Nvs& nvs, const char* clave, int valor){
	nvs.guardar(clave, valor);
	return nvs.leer(clave, -999999) == valor;
}

bool configuracionGuardar(const ConfiguracionSolicitud& solicitud){
	bool ok = true;
	Nvs vel("motores");
	Nvs tie("tiempos");
	Nvs sen("sensores");
	Nvs sis("sistema");
	const ConfiguracionValores& v = solicitud.valores;
	const uint32_t m = solicitud.mascara;

	if(m & CFG_MOTOR_NORMAL_I){ ok = guardarVerificar(vel, "velocidad_nI", v.normalI) && ok; }
	if(m & CFG_MOTOR_NORMAL_D){ ok = guardarVerificar(vel, "velocidad_nD", v.normalD) && ok; }
	if(m & CFG_MOTOR_ATAQUE_I){ ok = guardarVerificar(vel, "velocidad_aI", v.ataqueI) && ok; }
	if(m & CFG_MOTOR_ATAQUE_D){ ok = guardarVerificar(vel, "velocidad_aD", v.ataqueD) && ok; }
	if(m & CFG_MOTOR_PRON_I){ ok = guardarVerificar(vel, "velocidad_pI", v.pronI) && ok; }
	if(m & CFG_MOTOR_PRON_D){ ok = guardarVerificar(vel, "velocidad_pD", v.pronD) && ok; }
	if(m & CFG_MOTOR_MAX_I){ ok = guardarVerificar(vel, "velocidad_mI", v.maxI) && ok; }
	if(m & CFG_MOTOR_MAX_D){ ok = guardarVerificar(vel, "velocidad_mD", v.maxD) && ok; }
	if(m & CFG_MOTOR_GIRO_I){ ok = guardarVerificar(vel, "velocidad_gI", v.giroI) && ok; }
	if(m & CFG_MOTOR_GIRO_D){ ok = guardarVerificar(vel, "velocidad_gD", v.giroD) && ok; }

	if(m & CFG_TIEMPO_CORTO){ ok = guardarVerificar(tie, "tof_corto_plazo", v.tiempoCorto) && ok; }
	if(m & CFG_TIEMPO_LARGO){ ok = guardarVerificar(tie, "tof_largo_plazo", v.tiempoLargo) && ok; }
	if(m & CFG_TIEMPO_RETRO){ ok = guardarVerificar(tie, "retroceso", v.tiempoRetro) && ok; }
	if(m & CFG_TIEMPO_RECTA){ ok = guardarVerificar(tie, "recta_star", v.tiempoRecta) && ok; }
	if(m & CFG_TIEMPO_GIRO){ ok = guardarVerificar(tie, "giro_star", v.tiempoGiro) && ok; }

	if(m & CFG_SENSOR_DIST_MAX){ ok = guardarVerificar(sen, "dist_max_mm", v.distMax) && ok; }
	if(m & CFG_SENSOR_UMBRAL){ ok = guardarVerificar(sen, "umbral_color", v.umbral) && ok; }

	if(m & CFG_SISTEMA_MODO){ ok = guardarVerificar(sis, "modo", v.modo) && ok; }
	if(m & CFG_SISTEMA_MONITOR){ ok = guardarVerificar(sis, "monitor", v.monitor) && ok; }
	if(m & CFG_SISTEMA_ESTRATEGIA){ ok = guardarVerificar(sis, "estrategia", v.estrategia) && ok; }

	return ok;
}

static void agregarMotor(cJSON* motores, const char* nombre, int izq, int der){
	cJSON* grupo = cJSON_AddObjectToObject(motores, nombre);
	cJSON_AddNumberToObject(grupo, "izq", izq);
	cJSON_AddNumberToObject(grupo, "der", der);
}

bool configuracionSerializarPerfil(const ConfiguracionValores& v, char* destino, size_t max){
	if(destino == nullptr || max == 0){
		return false;
	}
	cJSON* raiz = cJSON_CreateObject();
	if(raiz == nullptr){
		return false;
	}
	cJSON* motores = cJSON_AddObjectToObject(raiz, "motores");
	agregarMotor(motores, "normal", v.normalI, v.normalD);
	agregarMotor(motores, "ataque", v.ataqueI, v.ataqueD);
	agregarMotor(motores, "pronunciado", v.pronI, v.pronD);
	agregarMotor(motores, "maximo", v.maxI, v.maxD);
	agregarMotor(motores, "giro", v.giroI, v.giroD);

	cJSON* tiempos = cJSON_AddObjectToObject(raiz, "tiempos");
	cJSON_AddNumberToObject(tiempos, "tof_corto_plazo", v.tiempoCorto);
	cJSON_AddNumberToObject(tiempos, "tof_largo_plazo", v.tiempoLargo);
	cJSON_AddNumberToObject(tiempos, "retroceso", v.tiempoRetro);
	cJSON_AddNumberToObject(tiempos, "recta_star", v.tiempoRecta);
	cJSON_AddNumberToObject(tiempos, "giro_star", v.tiempoGiro);

	cJSON* sensores = cJSON_AddObjectToObject(raiz, "sensores");
	cJSON_AddNumberToObject(sensores, "dist_max_mm", v.distMax);
	cJSON_AddNumberToObject(sensores, "umbral_color", v.umbral);

	cJSON* sistema = cJSON_AddObjectToObject(raiz, "sistema");
	cJSON_AddNumberToObject(sistema, "monitor", v.monitor);
	cJSON_AddNumberToObject(sistema, "estrategia", v.estrategia);

	char* texto = cJSON_PrintUnformatted(raiz);
	cJSON_Delete(raiz);
	if(texto == nullptr){
		return false;
	}
	size_t largo = strlen(texto);
	bool ok = largo < max;
	if(ok){
		memcpy(destino, texto, largo + 1);
	}
	free(texto);
	return ok;
}

void configuracionPublicarSnapshot(cJSON* raiz){
	if(raiz == nullptr){
		return;
	}
	Nvs vel("motores");
	Nvs tie("tiempos");
	Nvs sen("sensores");
	Nvs sis("sistema");

	cJSON* motores = cJSON_AddObjectToObject(raiz, "motores");
	agregarMotor(motores, "normal", vel.leer("velocidad_nI", 700), vel.leer("velocidad_nD", 700));
	agregarMotor(motores, "ataque", vel.leer("velocidad_aI", 950), vel.leer("velocidad_aD", 800));
	agregarMotor(motores, "pronunciado", vel.leer("velocidad_pI", 950), vel.leer("velocidad_pD", 600));
	agregarMotor(motores, "maximo", vel.leer("velocidad_mI", 1023), vel.leer("velocidad_mD", 1023));
	agregarMotor(motores, "giro", vel.leer("velocidad_gI", 950), vel.leer("velocidad_gD", -800));

	cJSON* tiempos = cJSON_AddObjectToObject(raiz, "tiempos");
	cJSON_AddNumberToObject(tiempos, "tof_corto_plazo", tie.leer("tof_corto_plazo", 250));
	cJSON_AddNumberToObject(tiempos, "tof_largo_plazo", tie.leer("tof_largo_plazo", 2000));
	cJSON_AddNumberToObject(tiempos, "retroceso", tie.leer("retroceso", 1000));
	cJSON_AddNumberToObject(tiempos, "recta_star", tie.leer("recta_star", 2000));
	cJSON_AddNumberToObject(tiempos, "giro_star", tie.leer("giro_star", 500));

	cJSON* sensores = cJSON_AddObjectToObject(raiz, "sensores");
	cJSON_AddNumberToObject(sensores, "dist_max_mm", sen.leer("dist_max_mm", maxd));
	cJSON_AddNumberToObject(sensores, "umbral_color", sen.leer("umbral_color", 1000));
	cJSON* dirs = cJSON_AddArrayToObject(sensores, "dir");
	for(int i = 0; i < 6; i++){
		cJSON_AddItemToArray(dirs, cJSON_CreateNumber(dir[i]));
	}

	cJSON* sistema = cJSON_AddObjectToObject(raiz, "sistema");
	cJSON_AddNumberToObject(sistema, "modo", sis.leer("modo", 0));
	cJSON_AddNumberToObject(sistema, "monitor", sis.leer("monitor", 2));
	cJSON_AddNumberToObject(sistema, "estrategia", sis.leer("estrategia", 0));
}
