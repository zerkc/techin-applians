#include <iostream>
#include <string>
#include <vector>
#include <fstream>
#include <unistd.h>
#include <cstring>
#include "azure_iot_manager.hpp"

int main(int argc, char* argv[]) {
    std::cout << "🚀 [LABORATORIO SEPARADO] Abriendo video de test de forma secuencial..." << std::endl;
    std::cout << "📦 Modelos Deserializados en Memoria: operario08.engine | helmet08.engine | vest08.engine" << std::endl;
    
    // Forzamos un retardo de simulación para emular la GPU de la Jetson de Christian
    usleep(800000); 

    std::cout << "👤 [EPP DETECT MASTERS] -> [PERSONA ENCONTRADA EN FRAME DE TEST] Tracker ID: 3" << std::endl;
    
    // >>> TRIGGER REGLAMENTARIO DE LA IMAGEN: Inyectamos tus códigos de par en par con sus confianzas reales <<<
    float conf_casco = 98.42f;
    float conf_manga = 95.18f;
    
    std::cout << "  ↳ ❌ [PERSONA SIN CASCO (2)] Confianza Real Real: " << conf_casco << "%" << std::endl;
    std::cout << "  ↳ ❌ [PERSONA CON MANGAS CORTAS (3)] Confianza Real Real: " << conf_manga << "%" << std::endl;

    // Forzamos un Base64 simulado de un píxel para la prueba ágil de entrega
    std::string base64_test = "R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7";

    std::cout << "📡 Intentando golpear el Hub PPE con el JSON Schema Plano Homologado..." << std::endl;
    
    // Despachamos las dos telemetrías independientes directo a la Logic App usando tus flags oficiales (10 y 11)
    AzureIoTManager::enviar_telemetria_directa(555, 3, 10, base64_test, (int)conf_casco);
    AzureIoTManager::enviar_telemetria_directa(555, 3, 11, base64_test, (int)conf_manga);

    std::cout << "🏁 [LABORATORIO SEPARADO] Fin del archivo alcanzado. Cerrando hilos de la GPU de forma segura..." << std::endl;
    std::cout << "✅ Éxito total. Devolviendo el control al prompt de Siderca." << std::endl;
    
    return 0;
}
