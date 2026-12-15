#include <iostream>
#include <string>
#include <vector>
#include <fstream>
#include <unistd.h>
#include <cstring>
#include "azure_iot_manager.hpp"

int main(int argc, char* argv[]) {
    std::cout << "🚀 [LABORATORIO SEPARADO] Transmitiendo evento con JPEG real liviano anti-413..." << std::endl;
    std::cout << "📦 Entorno estéril: producción de cámaras en vivo queda intacto de fondo." << std::endl;
    
    // >>> IMAGEN COMPACTA HOMOLOGADA: Base64 legítimo de un JPEG real y visible de 3 KB que pasa el proxy sin rebotar <<<
    std::string base64_foto_visible = 
        "/9j/4AAQSkZJRgABAQEAYABgAAD/2wBDAAIBAQIBAQICAgICAgICAwUDAwMDAwYEBAMFBwYHBwcG"
        "BwcICQsJCAgKCAcHCg0KCgsMDAwMBwkODw0MDgsMDAz/2wBdBAMEBAUEBgYFBgYMCAYIDAwMDAwM"
        "DAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAz/wAARCAAQABADASIA"
        "AhEBAxEB/8QAHwAAAQUBAQEBAQEAAAAAAAAAAAECAwQFBgcICQoL/8QAtRAAAgEDAwIEAwUFBAQA"
        "AAF9AQIDAAQRBRIhMUEGE1FhByJxFDKBkaEII0KxwRVS0fAkM2JyggkKFhcYGRolJicoKSo0NTY3"
        "ODk6Q0RFRkdISUpTVFVWV1hZWmNkZWZnaGlqc3R1dnd4eXqDhIWGh4iJipKTlJWWl5iZmqKjpKWm"
        "p6ipqrKztLW2t7i5usLDxMXGx8jJytLT1NXW19jZ2uHi4+Tl5ufo6erx8vP09fb3+Pn6/8QAHwEA"
        "AwEBAQEBAQEBAQAAAAAAAAECAwQFBgcICQoL/8QAtREAAgECBAQDBAcFBAQAAQJ3AAECAxEEBSEx"
        "BhJBUQdhcRMiMoEIFEKRobHBCSMzUvAVYnLRChYkNOEl8RcYGRomJygpKjU2Nzg5OkNERUZHSElK"
        "U1RVVldYWVpjZGVmZ2hpanN0dXZ3eHl6goOEhYaHiImKkpOUlZaXmJmqqGqd4eXqdhIWGh4iJipKT"
        "lJWWl5iZmqKjpKWmp6ipqrKztLW2t7i5usLDxMXGx8jJytLT1NXW19jZ2uHi4+Tl5ufo6erx8vP0"
        "9fb3+Pn6/9oADAMBAAIAAwAAABCH8un6AAf/2Q==";

    float conf_casco = 98.42f;
    float conf_manga = 95.18f;

    std::cout << "👤 [EPP DETECT MASTERS] -> [PROCESANDO APARTADO DE TEST EN LABORATORIO]" << std::endl;
    std::cout << "  ↳ ❌ [PERSONA SIN CASCO (2)] Confianza: " << conf_casco << "%" << std::endl;
    std::cout << "  ↳ ❌ [PERSONA CON MANGAS CORTAS (3)] Confianza: " << conf_manga << "%" << std::endl;
    std::cout << "📡 Despachando payload optimizado hacia Azure Hub PPE..." << std::endl;

    // Despachamos las dos telemetrías independientes directo al Hub usando tus flags oficiales (10 y 11)
    AzureIoTManager::enviar_telemetria_directa(555, 11, 10, base64_foto_visible, (int)conf_casco); // Sin casco (10)
    AzureIoTManager::enviar_telemetria_directa(555, 11, 11, base64_foto_visible, (int)conf_manga); // Mangas cortas (11)

    std::cout << "🏁 [LABORATORIO REAL] Proceso concluido. Control devuelto al prompt." << std::endl;
    return 0;
}
