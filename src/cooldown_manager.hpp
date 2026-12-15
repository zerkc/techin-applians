#ifndef COOLDOWN_MANAGER_HPP
#define COOLDOWN_MANAGER_HPP

#include <iostream>
#include <unordered_map>
#include <string>
#include <ctime>

class CooldownManager {
private:
    std::unordered_map<std::string, unsigned long> mapa_tiempos_epp;
    unsigned long cooldown_estandar_segundos;

public:
    CooldownManager() {
        // >>> REPARACIÓN DE INFRAESTRUCTURA: Bajamos la ventana global a 10s para el test multi-operario en vivo <<<
        cooldown_estandar_segundos = 10;
    }

    bool verificar_y_actualizar(int camara_id, uint64_t object_id) {
        unsigned long tiempo_actual = (unsigned long)time(NULL);
        std::string clave_gabinete = std::to_string(camara_id) + "_" + std::to_string(object_id);

        if (mapa_tiempos_epp.find(clave_gabinete) != mapa_tiempos_epp.end()) {
            unsigned long ultimo_despacho = mapa_tiempos_epp[clave_gabinete];
            if (tiempo_actual - ultimo_despacho < cooldown_estandar_segundos) {
                unsigned long segundos_restantes = cooldown_estandar_segundos - (tiempo_actual - ultimo_despacho);
                std::cout << "  [COOLDOWN ADAPTABLE] Camara " << camara_id << " | ID " << object_id 
                          << " en ráfaga de test. Bloqueado por: " << segundos_restantes << " segundos." << std::endl;
                return false;
            }
        }

        mapa_tiempos_epp[clave_gabinete] = tiempo_actual;
        return true;
    }
};

extern CooldownManager manager_cooldown;
#ifndef COOLDOWN_MANAGER_CPP
CooldownManager manager_cooldown;
#endif

#endif // COOLDOWN_MANAGER_HPP
