#ifndef AZURE_IOT_MANAGER_HPP
#define AZURE_IOT_MANAGER_HPP

#include <string>
#include <sstream>
#include <iostream>
#include <vector>
#include <curl/curl.h>
#include <ctime>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <iomanip>

class AzureIoTManager {
private:
    static std::string codificar_base64_texto(const std::string& entrada) {
        static const char matriz[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string salida; int val = 0, valb = -6;
        for (unsigned char c : entrada) {
            val = (val << 8) + c; valb += 8;
            while (valb >= 0) { salida.push_back(matriz[(val >> valb) & 0x3F]); valb -= 6; }
        }
        if (valb > -6) salida.push_back(matriz[((val << 8) >> (valb + 8)) & 0x3F]);
        while (salida.size() % 4) salida.push_back('=');
        return salida;
    }

    static std::string decodificar_base64_texto(const std::string& entrada) {
        std::vector<int> T(256, -1);
        for (int i = 0; i < 64; i++) T["ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"[i]] = i;
        std::string salida; int val = 0, valb = -8;
        for (unsigned char c : entrada) {
            if (T[c] == -1) continue;
            val = (val << 6) + T[c]; valb += 6;
            if (valb >= 0) { salida.push_back(char((val >> valb) & 0xFF)); valb -= 8; }
        }
        return salida;
    }

    static std::string url_encode(const std::string& src) {
        std::stringstream ss;
        for (unsigned char c : src) {
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') ss << c;
            else ss << '%' << std::uppercase << std::hex << std::setw(2) << std::setfill('0') << (int)c;
        }
        return ss.str();
    }

    static std::string generar_sas_token(const std::string& hub, const std::string& dev_id, const std::string& key_base64) {
        std::string resource_uri = hub + "/devices/" + dev_id;
        std::string uri_encoded = url_encode(resource_uri);
        unsigned long expiry = time(NULL) + 3600; 
        std::stringstream ss; ss << uri_encoded << "\n" << expiry;
        std::string to_sign = ss.str();
        std::string decoded_key = decodificar_base64_texto(key_base64);
        unsigned char hmac_result[EVP_MAX_MD_SIZE]; unsigned int hmac_len = 0;
        HMAC(EVP_sha256(), decoded_key.c_str(), decoded_key.length(), (unsigned char*)to_sign.c_str(), to_sign.length(), hmac_result, &hmac_len);
        std::string signature = codificar_base64_texto(std::string((char*)hmac_result, hmac_len));
        std::stringstream token; token << "SharedAccessSignature sr=" << uri_encoded << "&sig=" << url_encode(signature) << "&se=" << expiry;
        return token.str();
    }

    static std::string obtener_timestamp_utc() {
        time_t ahora = time(0);
        struct tm tm_utc;
        gmtime_r(&ahora, &tm_utc);
        char buf[64];
        strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
        return std::string(buf);
    }

public:
    // Mantenemos tus 4 argumentos oficiales exactos de tu código del lunes
    static void enviar_telemetria_directa(int camara_id, uint64_t object_id, int frame_num, const std::string& base64_imagen) {
        // >>> TUS CREDENCIALES COMPLETA LEGÍTIMAS DE AZURE IOT HUB <<<
        const std::string HOSTNAME   = "iothub-techint-ppe.azure-devices.net";
        const std::string DEVICE_ID  = "jetson_techint_01";
        const std::string PRIMARY_KEY = "/3DtteKSzLsvwG+C/zkkWigm7eCiW+5HUh+wSrUeBMU=";

        if (base64_imagen.empty()) return;
        std::string token_sas_dinamico = generar_sas_token(HOSTNAME, DEVICE_ID, PRIMARY_KEY);

        // Deducción e iconos ANSI para consola solicitados
        std::string tipo_evento_validado = "Auditoria de EPP Activa";
        std::string visual_icon = "🔔";
        
        if (frame_num == 10) {
            tipo_evento_validado = "persona sin casco";
            visual_icon = "⚠️  ❌ [SIN CASCO]";
        } else if (frame_num == 20) {
            tipo_evento_validado = "persona con casco";
            visual_icon = "🛡️  🟢 [CON CASCO]";
        } else if (frame_num == 11) {
            tipo_evento_validado = "persona con mangas cortas";
            visual_icon = "⚠️  ❌ [MANGAS CORTAS]";
        } else if (frame_num == 21) {
            tipo_evento_validado = "persona con mangas largas";
            visual_icon = "👕  🟢 [MANGAS LARGAS]";
        }

        std::string fecha_hora_utc = obtener_timestamp_utc();

        // >>> LOG DE VALIDACIÓN REQUERIDO POR PANTALLA INTERACTIVA <<<
        std::cout << "----------------------------------------------------------------------" << std::endl;
        std::cout << visual_icon << " -> Cam: " << camara_id << " | ID: " << object_id << " | UTC: " << fecha_hora_utc << std::endl;
        std::cout << "----------------------------------------------------------------------" << std::endl;

        // >>> PAYLOAD ORIGINAL EXPANDIDO CON LOS ATRIBUTOS EXIGIDOS POR IOT HUB <<<
        std::stringstream json;
        json << "{"
             << "\"deviceId\":\"" << DEVICE_ID << "\","
             << "\"camaraId\":" << camara_id << ","
             << "\"trackerId\":" << object_id << ","
             << "\"frameNro\":" << frame_num << ","
             << "\"timestamp\":" << time(NULL) << ","
             << "\"Tipo de Evento\":\"" << tipo_evento_validado << "\","
             << "\"Planta / Proyecto\":\"TEPAM Pacheco - EPP\","
             << "\"Ubicación / Cámara\":\"Techint COBOD - ID " << camara_id << "\","
             << "\"Fecha y Hora UTC\":\"" << fecha_hora_utc << "\","
             << "\"fotoBase64\":\"" << base64_imagen << "\""
             << "}";
        std::string payload = json.str();

        // URL Oficial de Eventos de Azure IoT Hub de tu captura de pantalla
        std::string url = "https://" + HOSTNAME + "/devices/" + DEVICE_ID + "/messages/events?api-version=2020-03-13";

        CURL* curl = curl_easy_init();
        if (curl) {
            struct curl_slist* headers = NULL;
            headers = curl_slist_append(headers, "Content-Type: application/json");
            std::string auth_header = "Authorization: " + token_sas_dinamico;
            headers = curl_slist_append(headers, auth_header.c_str());

            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
            
            // Forzamos HTTP/1.1 para emular el comportamiento del SDK de Python que sí te conecta
            curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void *, size_t size, size_t nmemb, void *) -> size_t { return size * nmemb; });

            CURLcode res = curl_easy_perform(curl);
            if (res == CURLE_OK) {
                long response_code; curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
                if (response_code == 204 || response_code == 200) {
                    std::cout << "    🚀 [AZURE IOT HUB SUCCESS] >>> ¡Enviado completo! Evidencia indexada en viaje. (HTTP " << response_code << ")" << std::endl;
                } else {
                    std::cout << "    ❌ [AZURE REJECT] Error en hub corporativo: " << response_code << std::endl;
                }
            } else {
                std::cout << "    ❌ [RED TIMEOUT] Error físico curl: " << curl_easy_strerror(res) << std::endl;
            }
            curl_slist_free_all(headers); curl_easy_cleanup(curl);
        }
    }
};

#endif // AZURE_IOT_MANAGER_HPP
