#include "Almacenamiento.h"
#include "esp_littlefs.h"
#include "esp_rom_crc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "Nvs.h"
#include <cstdio>
#include <cstdlib>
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

bool Almacenamiento::nombreValido(const char* nombre){
	if(nombre == nullptr){
		return false;
	}
	size_t largo = strlen(nombre);
	if(largo < 13 || largo > 16){
		return false;
	}
	if(strncmp(nombre, "combate_", 8) != 0){
		return false;
	}
	if(strcmp(nombre + largo - 4, ".bin") != 0){
		return false;
	}
	for(size_t i = 8; i < largo - 4; i++){
		if(nombre[i] < '0' || nombre[i] > '9'){
			return false;
		}
	}
	return true;
}

static int compararCombates(const void* a, const void* b){
	return strcmp(((const CombateInfo*)a)->nombre, ((const CombateInfo*)b)->nombre);
}

int Almacenamiento::listar(CombateInfo* info, int max){
	DIR* dir = opendir(RUTA_LITTLEFS);
	if(dir == nullptr){
		return 0;
	}

	int total = 0;
	int guardados = 0;
	struct dirent* entrada;
	while((entrada = readdir(dir)) != nullptr){
		if(!nombreValido(entrada->d_name)){
			continue;
		}

		char ruta[300];
		snprintf(ruta, sizeof(ruta), "%s/%s", RUTA_LITTLEFS, entrada->d_name);
		FILE* f = fopen(ruta, "rb");
		if(f == nullptr){
			continue;
		}
		CabeceraCombate cab;
		if(fread(&cab, sizeof(cab), 1, f) != 1 || cab.magic != MAGIC_COMBATE || cab.version != VERSION_COMBATE || cab.tam_muestra != sizeof(Datos)){
			fclose(f);
			continue;
		}
		if(fseek(f, 0, SEEK_END) != 0){
			fclose(f);
			continue;
		}
		long bytes = ftell(f);
		fclose(f);
		if(bytes < (long)sizeof(cab)){
			continue;
		}
		uint64_t esperado = (uint64_t)sizeof(cab) + (uint64_t)cab.num_muestras * cab.tam_muestra;
		if((uint64_t)bytes != esperado){
			continue;
		}
		if(info != nullptr && guardados < max){
			size_t largoNombre = strlen(entrada->d_name);
			if(largoNombre >= sizeof(info[guardados].nombre)){
				largoNombre = sizeof(info[guardados].nombre) - 1;
			}
			memcpy(info[guardados].nombre, entrada->d_name, largoNombre);
			info[guardados].nombre[largoNombre] = '\0';
			info[guardados].bytes = (uint32_t)bytes;
			info[guardados].muestras = cab.num_muestras;
			info[guardados].uptime0_ms = cab.uptime0_ms;
			info[guardados].resultado = cab.resultado;
			guardados++;
		}
		total++;
	}
	closedir(dir);
	if(info != nullptr && guardados > 1){
		qsort(info, guardados, sizeof(CombateInfo), compararCombates);
	}
	return total;
}

int Almacenamiento::listarCombates(){
	return listar(nullptr, 0);
}

bool Almacenamiento::borrarCombate(const char* nombre){
	if(!nombreValido(nombre)){
		return false;
	}
	char ruta[300];
	snprintf(ruta, sizeof(ruta), "%s/%s", RUTA_LITTLEFS, nombre);
	return remove(ruta) == 0;
}

bool Almacenamiento::abrirCombate(const char* nombre, CombateArchivo* archivo){
	if(!nombreValido(nombre) || archivo == nullptr){
		return false;
	}
	memset(archivo, 0, sizeof(CombateArchivo));
	char ruta[300];
	snprintf(ruta, sizeof(ruta), "%s/%s", RUTA_LITTLEFS, nombre);
	FILE* f = fopen(ruta, "rb");
	if(f == nullptr){
		return false;
	}
	CabeceraCombate cab;
	if(fread(&cab, sizeof(cab), 1, f) != 1 || cab.magic != MAGIC_COMBATE || cab.version != VERSION_COMBATE || cab.tam_muestra != sizeof(Datos)){
		fclose(f);
		return false;
	}
	if(fseek(f, 0, SEEK_END) != 0){
		fclose(f);
		return false;
	}
	long bytes = ftell(f);
	if(bytes < (long)sizeof(cab)){
		fclose(f);
		return false;
	}
	uint64_t esperado = (uint64_t)sizeof(cab) + (uint64_t)cab.num_muestras * cab.tam_muestra;
	if((uint64_t)bytes != esperado){
		fclose(f);
		return false;
	}
	if(fseek(f, 0, SEEK_SET) != 0){
		fclose(f);
		return false;
	}
	archivo->archivo = f;
	archivo->cabecera = cab;
	archivo->bytes = (uint32_t)bytes;
	return true;
}

size_t Almacenamiento::leerCombate(CombateArchivo* archivo, void* datos, size_t largo){
	if(archivo == nullptr || archivo->archivo == nullptr || datos == nullptr || largo == 0){
		return 0;
	}
	return fread(datos, 1, largo, archivo->archivo);
}

void Almacenamiento::cerrarCombate(CombateArchivo* archivo){
	if(archivo != nullptr && archivo->archivo != nullptr){
		fclose(archivo->archivo);
		archivo->archivo = nullptr;
	}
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
