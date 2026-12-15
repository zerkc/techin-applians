#include <gst/gst.h>
#include <glib.h>
#include <iostream>
#include "probes.hpp"

static GMainLoop *loop = NULL;

static void cb_rtspsrc_newpad (GstElement * rtspsrc, GstPad * pad, gpointer data) {
    GstElement *depay = (GstElement *) data;
    GstPad *sink_pad = gst_element_get_static_pad (depay, "sink");
    if (sink_pad && !gst_pad_is_linked (sink_pad)) {
        GstCaps *caps = gst_pad_query_caps (pad, NULL);
        GstStructure *str = gst_caps_get_structure (caps, 0);
        if (g_strrstr (gst_structure_get_name (str), "rtp")) {
            gst_pad_link (pad, sink_pad);
        }
        if (caps) gst_caps_unref (caps);
    }
    if (sink_pad) gst_object_unref (sink_pad);
}

int main (int argc, char *argv[]) {
    gst_init (&argc, &argv);
    loop = g_main_loop_new (NULL, FALSE);

    GstElement *pipeline   = gst_pipeline_new ("pipeline-techint-cpp");
    GstElement *streammux  = gst_element_factory_make ("nvstreammux", "streammux");
    GstElement *pgie       = gst_element_factory_make ("nvinfer", "primary-gie");
    GstElement *tracker    = gst_element_factory_make ("nvtracker", "tracker_techint");
    GstElement *sgie0      = gst_element_factory_make ("nvinfer", "secondary-gie-cascos");
    GstElement *sgie1      = gst_element_factory_make ("nvinfer", "secondary-gie-mangas");
    GstElement *tiler      = gst_element_factory_make ("nvmultistreamtiler", "tiler");
    GstElement *osd        = gst_element_factory_make ("nvdsosd", "osd");
    GstElement *nvvidconv  = gst_element_factory_make ("nvvideoconvert", "nvvidconv");
    GstElement *capsfilter = gst_element_factory_make ("capsfilter", "capsfilter");
    GstElement *sink       = gst_element_factory_make ("fakesink", "sink");

    GstElement *src1   = gst_element_factory_make ("rtspsrc", "src1");
    GstElement *depay1 = gst_element_factory_make ("rtph265depay", "depay1");
    GstElement *parse1 = gst_element_factory_make ("h265parse", "parse1");
    GstElement *dec1   = gst_element_factory_make ("nvv4l2decoder", "dec1");

    GstElement *src2   = gst_element_factory_make ("rtspsrc", "src2");
    GstElement *depay2 = gst_element_factory_make ("rtph265depay", "depay2");
    GstElement *parse2 = gst_element_factory_make ("h265parse", "parse2");
    GstElement *dec2   = gst_element_factory_make ("nvv4l2decoder", "dec2");

    if (!pipeline || !streammux || !pgie || !tracker || !sgie0 || !sgie1 || !tiler || !osd || !nvvidconv || !capsfilter || !sink ||
        !src1 || !depay1 || !parse1 || !dec1 || !src2 || !depay2 || !parse2 || !dec2) {
        std::cout << "Error creando componentes GStreamer H265 RTSP" << std::endl; return -1;
    }

    // Configuración TCP fluida
    g_object_set (G_OBJECT (src1), "location", "rtsp://UXSOLUTIONS:ADMUX2025@98.97.148.7:555/path/to/stream1", "latency", 200, "protocols", 4, "drop-on-latency", TRUE, NULL);
    g_object_set (G_OBJECT (src2), "location", "rtsp://UXSOLUTIONS:ADMUX2025@98.97.148.7:556/path/to/stream1", "latency", 200, "protocols", 4, "drop-on-latency", TRUE, NULL);

    // >>> UNIFICACIÓN DE RELOJES EN VIVO NATIVA <<<
    // live-source=TRUE y un batched-push-timeout bajo (10ms) obliga al muxer a empujar lo que tenga de inmediato sin congelarse si la otra cámara no envía nada
    g_object_set (G_OBJECT (streammux), "width", 1920, "height", 1080, "batch-size", 2, "batched-push-timeout", 10000, "live-source", TRUE, NULL);
    g_object_set (G_OBJECT (tiler), "rows", 1, "columns", 2, "width", 1920, "height", 1080, NULL);
    
    g_object_set (G_OBJECT (pgie), "config-file-path", "/workspace/techint_epp/configs/config_infer_person.txt", NULL);
    g_object_set (G_OBJECT (sgie0), "config-file-path", "/workspace/techint_epp/configs/config_infer_casco.txt", NULL);
    g_object_set (G_OBJECT (sgie1), "config-file-path", "/workspace/techint_epp/configs/config_infer_mangas.txt", NULL);
    
    g_object_set (G_OBJECT (tracker),
        "ll-lib-file", "/opt/nvidia/deepstream/deepstream/lib/libnvds_nvmultiobjecttracker.so",
        "ll-config-file", "/opt/nvidia/deepstream/deepstream/samples/configs/deepstream-app/config_tracker_IOU.yml",
        "tracker-width", 640, "tracker-height", 384, NULL);

    g_object_set (G_OBJECT (nvvidconv), "nvbuf-memory-type", 1, "compute-hw", 1, NULL);
    
    // Forzamos al fakesink a NO sincronizar de forma estricta para que el stream de red corra asíncrono y libre
    g_object_set (G_OBJECT (sink), "sync", FALSE, NULL); 

    GstCaps *caps = gst_caps_from_string("video/x-raw, format=(string)BGR");
    g_object_set (G_OBJECT (capsfilter), "caps", caps, NULL); gst_caps_unref (caps);

    gst_bin_add_many (GST_BIN (pipeline), src1, depay1, parse1, dec1, src2, depay2, parse2, dec2, 
                      streammux, pgie, tracker, sgie0, sgie1, tiler, osd, nvvidconv, capsfilter, sink, NULL);
    
    g_signal_connect (G_OBJECT (src1), "pad-added", G_CALLBACK (cb_rtspsrc_newpad), depay1);
    g_signal_connect (G_OBJECT (src2), "pad-added", G_CALLBACK (cb_rtspsrc_newpad), depay2);

    if (!gst_element_link_many (depay1, parse1, dec1, NULL)) return -1;
    if (!gst_element_link_many (depay2, parse2, dec2, NULL)) return -1;

    GstPad *mux_sink_pad0 = gst_element_request_pad_simple (streammux, "sink_0");
    GstPad *dec_src_pad1  = gst_element_get_static_pad (dec1, "src");
    gst_pad_link (dec_src_pad1, mux_sink_pad0);
    gst_object_unref (mux_sink_pad0); gst_object_unref (dec_src_pad1);

    GstPad *mux_sink_pad1 = gst_element_request_pad_simple (streammux, "sink_1");
    GstPad *dec_src_pad2  = gst_element_get_static_pad (dec2, "src");
    gst_pad_link (dec_src_pad2, mux_sink_pad1);
    gst_object_unref (mux_sink_pad1); gst_object_unref (dec_src_pad2);

    if (!gst_element_link_many (streammux, pgie, tracker, sgie0, sgie1, tiler, osd, nvvidconv, capsfilter, sink, NULL)) return -1;

    GstPad *conv_src_pad_final = gst_element_get_static_pad (capsfilter, "src");
    gst_pad_add_probe (conv_src_pad_final, GST_PAD_PROBE_TYPE_BUFFER, analytics_src_pad_buffer_probe, NULL, NULL);
    gst_object_unref (conv_src_pad_final);

    std::cout << ">>> [TECHINT PROD] Pipeline RTSP Asincrono Desbloqueado..." << std::endl;
    gst_element_set_state (pipeline, GST_STATE_PLAYING);
    g_main_loop_run (loop);

    gst_element_set_state (pipeline, GST_STATE_NULL);
    gst_object_unref (GST_OBJECT (pipeline)); g_main_loop_unref (loop);
    return 0;
}
