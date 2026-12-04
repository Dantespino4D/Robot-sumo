#ifndef CONFIGURACIONROBOT_H
#define CONFIGURACIONROBOT_H

#include <cstddef>
#include <cstdint>
#include "cJSON.h"

enum : uint32_t {
	CFG_MOTOR_NORMAL_I = 1u << 0,
	CFG_MOTOR_NORMAL_D = 1u << 1,
	CFG_MOTOR_ATAQUE_I = 1u << 2,
	CFG_MOTOR_ATAQUE_D = 1u << 3,
	CFG_MOTOR_PRON_I = 1u << 4,
	CFG_MOTOR_PRON_D = 1u << 5,
	CFG_MOTOR_MAX_I = 1u << 6,
	CFG_MOTOR_MAX_D = 1u << 7,
	CFG_MOTOR_GIRO_I = 1u << 8,
	CFG_MOTOR_GIRO_D = 1u << 9,
	CFG_TIEMPO_CORTO = 1u << 10,
	CFG_TIEMPO_LARGO = 1u << 11,
	CFG_TIEMPO_RETRO = 1u << 12,
	CFG_TIEMPO_RECTA = 1u << 13,
	CFG_TIEMPO_GIRO = 1u << 14,
	CFG_SENSOR_DIST_MAX = 1u << 15,
	CFG_SENSOR_UMBRAL = 1u << 16,
	CFG_SISTEMA_MODO = 1u << 17,
	CFG_SISTEMA_MONITOR = 1u << 18,
	CFG_SISTEMA_ESTRATEGIA = 1u << 19,
};

constexpr uint32_t CFG_MASCARA_PERFIL = ((1u << 20) - 1u) & ~CFG_SISTEMA_MODO;

struct ConfiguracionValores {
	int normalI = 700;
	int normalD = 700;
	int ataqueI = 950;
	int ataqueD = 800;
	int pronI = 950;
	int pronD = 600;
	int maxI = 1023;
	int maxD = 1023;
	int giroI = 950;
	int giroD = -800;
	int tiempoCorto = 250;
	int tiempoLargo = 2000;
	int tiempoRetro = 1000;
	int tiempoRecta = 2000;
	int tiempoGiro = 500;
	int distMax = 2000;
	int umbral = 1000;
	int modo = 0;
	int monitor = 2;
	int estrategia = 0;
};

struct ConfiguracionSolicitud {
	int fd = -1;
	char requestId[32] = {0};
	uint32_t mascara = 0;
	ConfiguracionValores valores;
};

struct ConfiguracionResultado {
	bool ok = true;
	char codigo[24] = {0};
	char campo[64] = {0};
	char mensaje[96] = {0};
};

ConfiguracionResultado configuracionValidar(cJSON* payload, ConfiguracionSolicitud* salida);
bool configuracionGuardar(const ConfiguracionSolicitud& solicitud);
void configuracionPublicarSnapshot(cJSON* raiz);
bool configuracionSerializarPerfil(const ConfiguracionValores& valores, char* destino, size_t max);

#endif
