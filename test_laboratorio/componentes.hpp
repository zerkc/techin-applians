#ifndef COMPONENTES_HPP
#define COMPONENTES_HPP

#include <gst/gst.h>

inline void configurar_gstreamer_hardware(GstElement *src, GstElement *streammux, GstElement *pgie, GstElement *sgie1, GstElement *sgie2, GstElement *tracker, GstElement *nvvidconv, GstElement *sink, const std::string& path) {
    g_object_set(G_OBJECT(src), "location", path.c_str(), NULL);
    
    g_object_set(G_OBJECT(streammux), "width", 1920, "height", 1080, "batch-size", 1, "batched-push-timeout", 40000, "nvbuf-memory-type", 0, NULL);
    
    // >>> SINTONÍA DE TEST: Forzamos intervalo cero en el PGIE para que no se saltee cuadros del video <<<
    g_object_set(G_OBJECT(pgie), "config-file-path", "/workspace/techint_epp/configs/config_infer_person.txt", "interval", 0, NULL);
    g_object_set(G_OBJECT(sgie1), "config-file-path", "/workspace/techint_epp/configs/config_infer_cascos.txt", NULL);
    g_object_set(G_OBJECT(sgie2), "config-file-path", "/workspace/techint_epp/configs/config_infer_mangas.txt", NULL);

    g_object_set(G_OBJECT(tracker),
        "ll-lib-file", "/opt/nvidia/deepstream/deepstream/lib/libnvds_nvmultiobjecttracker.so",
        "ll-config-file", "/opt/nvidia/deepstream/deepstream/samples/configs/deepstream-app/config_tracker_NvDCF_perf.yml",
        "tracker-width", 640, "tracker-height", 384, NULL);

    g_object_set(G_OBJECT(nvvidconv), "nvbuf-memory-type", 0, "compute-hw", 1, NULL);
    
    // Dejamos sync=FALSE para velocidad, pero el intervalo cero asegura captura total
    g_object_set(G_OBJECT(sink), "sync", FALSE, NULL); 
}

#endif // COMPONENTES_HPP
