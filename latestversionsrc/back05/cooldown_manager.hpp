#ifndef COOLDOWN_MANAGER_HPP
#define COOLDOWN_MANAGER_HPP

#include <chrono>
#include <map>
#include <string>
#include <iomanip>
#include <sstream>
#include <iostream>

class CooldownManager {
private:
    std::map<uint64_t, std::chrono::steady_clock::time_point> registro_tiempos;
    const int TIEMPO_COOLDOWN_SEGUNDOS = 180;

public:
    std::string obtener_timestamp_string() {
        auto ahora = std::chrono::system_clock::now();
        auto tiempo_c = std::chrono::system_clock::to_time_t(ahora);
        std::tm t;
        localtime_r(&tiempo_c, &t);
        std::stringstream ss;
        ss << std::put_time(&t, "%Y%m%d_%H%M%S");
        return ss.str();
    }

    bool verificar_y_actualizar(int camara_id, uint64_t object_id) {
        uint64_t hash_unicidad = (static_cast<uint64_t>(camara_id) << 32) | object_id;
        auto ahora_steady = std::chrono::steady_clock::now();
        
        auto it = registro_tiempos.find(hash_unicidad);

        if (it == registro_tiempos.end()) {
            registro_tiempos[hash_unicidad] = ahora_steady;
            return true;
        }

        auto tiempo_transcurrido = std::chrono::duration_cast<std::chrono::seconds>(ahora_steady - it->second).count();
        
        if (tiempo_transcurrido >= TIEMPO_COOLDOWN_SEGUNDOS) {
            registro_tiempos[hash_unicidad] = ahora_steady;
            return true;
        }

        std::cout << "  [COOLDOWN] Camara " << camara_id << " | ID " << object_id 
                  << " bloqueado de rafagas. Restan " << (TIEMPO_COOLDOWN_SEGUNDOS - tiempo_transcurrido) 
                  << " segundos." << std::endl;
                  
        return false;
    }
};

static CooldownManager manager_cooldown;

#endif
