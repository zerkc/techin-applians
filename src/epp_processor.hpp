#ifndef EPP_PROCESSOR_HPP
#define EPP_PROCESSOR_HPP

#include <gst/gst.h>
#include <iostream>
#include <algorithm>
#include <string>
#include <fstream>
#include <vector>
#include <cmath>
#include "gstnvdsmeta.h"
#include "nvbufsurface.h"
#include "nvbufsurftransform.h"
#include "guardar_jpeg.hpp"
#include "send_cooldown.hpp"
#include "buzzer.hpp"
#include "azure_iot_manager.hpp"
#include "ppe_rules.hpp"
#include "debug_flag.hpp"

// Bounding box of a DeepStream object, with the same integer truncation the rules have always used.
static ppe::Box box_from_object(const NvDsObjectMeta *obj_meta) {
    ppe::Box box;
    box.left = (int)obj_meta->rect_params.left;
    box.top = (int)obj_meta->rect_params.top;
    box.right = box.left + (int)obj_meta->rect_params.width;
    box.bottom = box.top + (int)obj_meta->rect_params.height;
    return box;
}

static void clear_display_text(NvDsObjectMeta *obj_meta) {
    if (obj_meta->text_params.display_text != NULL) {
        free(obj_meta->text_params.display_text); obj_meta->text_params.display_text = NULL;
    }
}

// Evaluates the PPE rules for a whole frame. Call it once per frame, not once per object.
static void evaluar_detecciones_gabinete(int camara_id, NvDsFrameMeta *frame_meta, uint8_t* frame_bgr_data, int img_width, int img_height, int pitch) {
    if (!frame_meta || !frame_bgr_data) return;

    // >>> LIMPIEZA DE PLANTA COMPLETA: Eliminamos las funciones de quemado manual de C++ <<<
    // Dejamos que el elemento nativo nvdsanalytics maneje e inyecte de forma exclusiva el polígono original

    // PASO 1 (single pass): collect accessories (components 2 and 3) and operators
    // (component 1, class 0, confidence >= threshold), applying the metadata side effects once.
    std::vector<ppe::Accessory> accessories;
    std::vector<ppe::Person> persons;

    for (NvDsObjectMetaList *l_obj = frame_meta->obj_meta_list; l_obj != NULL; l_obj = l_obj->next) {
        NvDsObjectMeta *obj_meta = (NvDsObjectMeta *) l_obj->data;
        if (!obj_meta) continue;

        if (obj_meta->unique_component_id == 2 || obj_meta->unique_component_id == 3) {
            ppe::Accessory acc;
            acc.component_id = obj_meta->unique_component_id;
            acc.class_id = obj_meta->class_id;
            acc.confidence_pct = obj_meta->confidence * 100.0f;
            acc.box = box_from_object(obj_meta);
            accessories.push_back(acc);

            clear_display_text(obj_meta);
        }
        else if (obj_meta->unique_component_id == 1 && obj_meta->class_id == 0) {
            float conf_persona = obj_meta->confidence * 100.0f;
            if (!ppe::person_passes_threshold(conf_persona)) continue;

            obj_meta->rect_params.border_width = 1;
            clear_display_text(obj_meta);

            ppe::Person person;
            person.track_id = obj_meta->object_id;
            person.box = box_from_object(obj_meta);
            person.confidence_pct = conf_persona;
            persons.push_back(person);
        }
    }

    // PASO 2: pure matching (person order, then accessory order).
    std::vector<ppe::Event> events = ppe::match_events(persons, accessories);

    // PASO 3: act on each event. Same log, cooldown, crop, JPEG, base64 and Azure send as before.
    for (const ppe::Event& ev : events) {
        const ppe::Person& persona = persons[ev.person_index];
        const ppe::Accessory& acc = accessories[ev.accessory_index];
        ppe::Rule rule = ppe::rule_for(acc.component_id, acc.class_id);

        uint64_t track_id_operario = persona.track_id;
        int p_left = persona.box.left;
        int p_top = persona.box.top;
        int p_right = persona.box.right;
        int p_bottom = persona.box.bottom;

        // Debug-only events (compliant: codes 20/21) log their rule line only with DEBUG=true, and never reach
        // the cooldown, buzzer, snapshot or Azure send below.
        const bool debug_only = ppe::is_debug_only(rule.code);
        if (!debug_only || debug_enabled()) {
            std::cout << "🔍 [REGLA COMPILADA] Cam: " << camara_id << " | ID Operario: " << track_id_operario
                      << " -> " << rule.message << " | Conf: " << acc.confidence_pct << "%" << std::endl;
        }
        if (debug_only) continue;

        // Gate BEFORE the JPEG write, so a blocked event writes no snapshot and sends nothing.
        // Key = camera + tracker + cloud event code (the same code Azure receives as frameNro).
        int mapa_nube = ppe::cloud_code(rule.code);
        int ventana = alert_cooldown_seconds();
        if (!alert_cooldown().allow_now(camara_id, track_id_operario, mapa_nube, ventana)) {
            std::cout << "  [COOLDOWN] Cam: " << camara_id << " | ID Operario: " << track_id_operario
                      << " | code " << mapa_nube << " blocked (window " << ventana << " s)" << std::endl;
            continue;
        }
        buzzer_notifier().notify(mapa_nube);  // cheap: queues the byte, the worker thread writes it

        std::string path_event = "/workspace/techint_epp/events/operario_" + std::to_string(track_id_operario) + ".jpg";

        int margen_contexto = 60;
        int x_min = std::max(0, p_left - margen_contexto);
        int y_min = std::max(0, p_top - margen_contexto);
        int p_right_ampliado = std::min(img_width, p_right + margen_contexto);
        int p_bottom_ampliado = std::min(img_height, p_bottom + margen_contexto);
        int width = p_right_ampliado - x_min;
        int height = p_bottom_ampliado - y_min;

        guardar_jpeg_plano(path_event, frame_bgr_data, img_width, img_height, pitch, x_min, y_min, width, height);

        std::ifstream f_img(path_event, std::ios::binary); std::string base64_real = "";
        if (f_img.is_open()) {
            std::vector<uint8_t> buffer((std::istreambuf_iterator<char>(f_img)), std::istreambuf_iterator<char>()); f_img.close();
            base64_real = calcular_base64_puro(buffer);
        }

        if (!base64_real.empty()) {
            AzureIoTManager::enviar_telemetria_directa(camara_id, track_id_operario, mapa_nube, base64_real, (int)acc.confidence_pct);
        }
    }
}

#endif // EPP_PROCESSOR_HPP
