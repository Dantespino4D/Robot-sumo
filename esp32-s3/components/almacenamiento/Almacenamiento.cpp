#include "Almacenamiento.h"
#include "esp_littlefs.h"
#include "esp_rom_crc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "Nvs.h"
#include <cstdio>
#include <cstring>
#include <dirent.h>

#define RUTA_LITTLEFS "/littlefs"
#define PARTICION_LITTLEFS "littlefs"
#define MAGIC_COMBATE 0x314D534Du
#define VERSION_COMBATE 1
#define FRECUENCIA_COMBATE 50
#define MAX_COMBATES 8

static const char* TAG = "almacenamiento";

bool Almacenamiento::montar(){
	esp_vfs_littlefs_conf_t conf = {};
	conf.base_path = RUTA_LITTLEFS;
	conf.partition_label = PARTICION_LITTLEFS;
	conf.format_if_mount_failed = false;

	esp_err_t err = esp_vfs_littlefs_register(&conf);
	if(err != ESP_OK){
		Nvs nvs("sistema");
		int32_t formateado = nvs.leer("littlefs_listo", 0);
		if(formateado == 0){
			ESP_LOGW(TAG, "LittleFS sin formatear, formateando una sola vez");
			if(esp_littlefs_format(PARTICION_LITTLEFS) == ESP_OK){
				nvs.guardar("littlefs_listo", 1);
				err = esp_vfs_littlefs_register(&conf);
			}
		}
	}
	if(err != ESP_OK){
		ESP_LOGE(TAG, "no se pudo montar LittleFS: %s", esp_err_to_name(err));
		return false;
	}
	limpiarTemporales();
	ESP_LOGI(TAG, "LittleFS montado, %d combates, %u bytes libres", listarCombates(), (unsigned)espacioLibre());
	return true;
}

bool Almacenamiento::guardarCombate(const Datos* buf, uint32_t n, uint32_t uptime0, uint8_t resultado){
	if(buf == nullptr || n == 0){
		ESP_LOGE(TAG, "combate sin muestras");
		return false;
	}

	char ruta[64];
	snprintf(ruta, sizeof(ruta), "%s/combate.tmp", RUTA_LITTLEFS);

	FILE* f = fopen(ruta, "wb");
	if(f == nullptr){
		ESP_LOGE(TAG, "no se pudo abrir el temporal");
		return false;
	}

	CabeceraCombate cab;
	memset(&cab, 0, sizeof(cab));
	cab.magic = MAGIC_COMBATE;
	cab.version = VERSION_COMBATE;
	cab.freq_hz = FRECUENCIA_COMBATE;
	cab.num_muestras = n;
	cab.tam_muestra = sizeof(Datos);
	cab.uptime0_ms = uptime0;
	cab.resultado = resultado;

	uint32_t crc = esp_rom_crc32_le(0, (const uint8_t*)&cab, sizeof(cab));
	crc = esp_rom_crc32_le(crc, (const uint8_t*)buf, n * sizeof(Datos));
	cab.crc = crc;

	bool ok = true;
	if(fwrite(&cab, sizeof(cab), 1, f) != 1){
		ok = false;
	}
	if(ok && fwrite(buf, sizeof(Datos), n, f) != n){
		ok = false;
	}
	if(fflush(f) != 0){
		ok = false;
	}
	if(fclose(f) != 0){
		ok = false;
	}
	if(!ok){
		remove(ruta);
		ESP_LOGE(TAG, "fallo al escribir el temporal");
		return false;
	}

	int indice = 1;
	for(; indice <= MAX_COMBATES; indice++){
		char destino[64];
		snprintf(destino, sizeof(destino), "%s/combate_%04d.bin", RUTA_LITTLEFS, indice);
		FILE* existe = fopen(destino, "rb");
		if(existe == nullptr){
			break;
		}
		fclose(existe);
	}
	if(indice > MAX_COMBATES){
		remove(ruta);
		ESP_LOGW(TAG, "STORAGE_FULL: no se sobrescriben combates");
		return false;
	}

	char destino[64];
	snprintf(destino, sizeof(destino), "%s/combate_%04d.bin", RUTA_LITTLEFS, indice);
	if(rename(ruta, destino) != 0){
		remove(ruta);
		ESP_LOGE(TAG, "no se pudo renombrar el combate");
		return false;
	}

	ESP_LOGI(TAG, "combate guardado: %s, %u muestras, resultado %u", destino, (unsigned)n, (unsigned)resultado);
	return true;
}

int Almacenamiento::listarCombates(){
	DIR* dir = opendir(RUTA_LITTLEFS);
	if(dir == nullptr){
		return 0;
	}

	int total = 0;
	struct dirent* entrada;
	while((entrada = readdir(dir)) != nullptr){
		if(strncmp(entrada->d_name, "combate_", 8) != 0){
			continue;
		}
		size_t len = strlen(entrada->d_name);
		if(len < 4 || strcmp(entrada->d_name + len - 4, ".bin") != 0){
			continue;
		}

		char ruta[300];
		snprintf(ruta, sizeof(ruta), "%s/%s", RUTA_LITTLEFS, entrada->d_name);
		FILE* f = fopen(ruta, "rb");
		if(f == nullptr){
			continue;
		}
		CabeceraCombate cab;
		if(fread(&cab, sizeof(cab), 1, f) == 1 && cab.magic == MAGIC_COMBATE && cab.tam_muestra == sizeof(Datos)){
			total++;
		}
		fclose(f);
	}
	closedir(dir);
	return total;
}

uint32_t Almacenamiento::espacioLibre(){
	size_t total = 0;
	size_t usado = 0;
	if(esp_littlefs_info(PARTICION_LITTLEFS, &total, &usado) != ESP_OK){
		return 0;
	}
	if(usado > total){
		return 0;
	}
	return (uint32_t)(total - usado);
}

uint32_t Almacenamiento::espacioTotal(){
	size_t total = 0;
	size_t usado = 0;
	if(esp_littlefs_info(PARTICION_LITTLEFS, &total, &usado) != ESP_OK){
		return 0;
	}
	return (uint32_t)total;
}

bool Almacenamiento::borrarTodo(){
	DIR* dir = opendir(RUTA_LITTLEFS);
	if(dir == nullptr){
		return false;
	}

	bool ok = true;
	struct dirent* entrada;
	while((entrada = readdir(dir)) != nullptr){
		if(strncmp(entrada->d_name, "combate_", 8) != 0){
			continue;
		}
		char ruta[300];
		snprintf(ruta, sizeof(ruta), "%s/%s", RUTA_LITTLEFS, entrada->d_name);
		if(remove(ruta) != 0){
			ok = false;
		}
	}
	closedir(dir);
	return ok;
}

void Almacenamiento::limpiarTemporales(){
	DIR* dir = opendir(RUTA_LITTLEFS);
	if(dir == nullptr){
		return;
	}

	struct dirent* entrada;
	while((entrada = readdir(dir)) != nullptr){
		size_t len = strlen(entrada->d_name);
		if(len < 4 || strcmp(entrada->d_name + len - 4, ".tmp") != 0){
			continue;
		}
		char ruta[300];
		snprintf(ruta, sizeof(ruta), "%s/%s", RUTA_LITTLEFS, entrada->d_name);
		remove(ruta);
	}
	closedir(dir);
}
