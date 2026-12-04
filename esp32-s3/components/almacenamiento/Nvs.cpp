#include "Nvs.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <cstdint>

Nvs::Nvs(const char* _nameE){
	nameE = _nameE;
}

void Nvs::guardar(const char* clave, int32_t valor){
	nvs_handle_t nvs;

	esp_err_t err = nvs_open_from_partition("configuracion", nameE, NVS_READWRITE, &nvs);
	if(err == ESP_OK){
		nvs_set_i32(nvs, clave, valor);
		nvs_commit(nvs);
		nvs_close(nvs);
	}
}

int32_t Nvs::leer(const char* clave, int32_t valor){
	nvs_handle_t nvs;

	esp_err_t err = nvs_open_from_partition("configuracion", nameE, NVS_READWRITE, &nvs);
	if(err == ESP_OK){
		nvs_get_i32(nvs, clave, &valor);
		nvs_close(nvs);
	}
	return valor;
}

void Nvs::guardarFloat(const char* clave, float valor){
	nvs_handle_t nvs;
	esp_err_t err = nvs_open_from_partition("configuracion", nameE, NVS_READWRITE, &nvs);
	if(err == ESP_OK){
		nvs_set_blob(nvs, clave, &valor, sizeof(float));
		nvs_commit(nvs);
		nvs_close(nvs);
	}
}

float Nvs::leerFloat(const char* clave, float valor){
	nvs_handle_t nvs;
	esp_err_t err = nvs_open_from_partition("configuracion", nameE, NVS_READWRITE, &nvs);
	if(err == ESP_OK){
		size_t size = sizeof(float);
		nvs_get_blob(nvs, clave, &valor, &size);
		nvs_close(nvs);
	}
	return valor;
}

bool Nvs::guardarBlob(const char* clave, const void* datos, size_t largo){
	if(clave == nullptr || datos == nullptr || largo == 0){
		return false;
	}
	nvs_handle_t nvs;
	esp_err_t err = nvs_open_from_partition("configuracion", nameE, NVS_READWRITE, &nvs);
	if(err != ESP_OK){
		return false;
	}
	err = nvs_set_blob(nvs, clave, datos, largo);
	if(err == ESP_OK){
		err = nvs_commit(nvs);
	}
	nvs_close(nvs);
	return err == ESP_OK;
}

bool Nvs::leerBlob(const char* clave, void* datos, size_t* largo){
	if(clave == nullptr || datos == nullptr || largo == nullptr){
		return false;
	}
	nvs_handle_t nvs;
	esp_err_t err = nvs_open_from_partition("configuracion", nameE, NVS_READONLY, &nvs);
	if(err != ESP_OK){
		return false;
	}
	size_t tam = *largo;
	err = nvs_get_blob(nvs, clave, datos, &tam);
	nvs_close(nvs);
	if(err != ESP_OK){
		return false;
	}
	*largo = tam;
	return true;
}

bool Nvs::borrarClave(const char* clave){
	if(clave == nullptr){
		return false;
	}
	nvs_handle_t nvs;
	esp_err_t err = nvs_open_from_partition("configuracion", nameE, NVS_READWRITE, &nvs);
	if(err != ESP_OK){
		return false;
	}
	err = nvs_erase_key(nvs, clave);
	if(err == ESP_OK){
		err = nvs_commit(nvs);
	}
	nvs_close(nvs);
	return err == ESP_OK;
}
