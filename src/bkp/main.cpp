#include <gst/gst.h>
#include <glib.h>
#include <iostream>
#include "probes.hpp"

static GMainLoop *loop = NULL;

static void cb_decodebin_newpad (GstElement * element, GstPad * pad, gpointer data) {
    GstElement *nvvidconv_pre = (GstElement *) data;
    GstPad *sink_pad = gst_element_get_static_pad (nvvidconv_pre, "sink");
    if (sink_pad && !gst_pad_is_linked (sink_pad)) {
        GstCaps *caps = gst_pad_query_caps (pad, NULL);
        GstStructure *str = gst_caps_get_structure (caps, 0);
        if (g_strrstr (gst_structure_get_name (str), "video")) gst_pad_link (pad, sink_pad);
        if (caps) gst_caps_unref (caps);
    }
    if (sink_pad) gst_object_unref (sink_pad);
}

int main (int argc, char *argv[]) {
    gst_init (&argc, &argv);
    loop = g_main_loop_new (NULL, FALSE);

    GstElement *pipeline     = gst_pipeline_new ("pipeline-techint-cpp");
    GstElement *source       = gst_element_factory_make ("filesrc", "source");
    GstElement *decoder      = gst_element_factory_make ("decodebin", "decoder_cpu");
    GstElement *nvvidconv_pre = gst_element_factory_make ("nvvideoconvert", "nvvidconv_pre");
    GstElement *streammux    = gst_element_factory_make ("nvstreammux", "streammux");
    GstElement *pgie         = gst_element_factory_make ("nvinfer", "primary-gie");
    GstElement *tracker      = gst_element_factory_make ("nvtracker", "tracker_techint");
    GstElement *tiler        = gst_element_factory_make ("nvmultistreamtiler", "tiler");
    GstElement *osd          = gst_element_factory_make ("nvdsosd", "osd");
    GstElement *nvvidconv    = gst_element_factory_make ("nvvideoconvert", "nvvidconv");
    GstElement *capsfilter   = gst_element_factory_make ("capsfilter", "capsfilter");
    GstElement *sink         = gst_element_factory_make ("fakesink", "sink");

    if (!pipeline || !source || !decoder || !nvvidconv_pre || !streammux || !pgie || !tracker || !tiler || !osd || !nvvidconv || !capsfilter || !sink) {
        std::cout << "Error creando componentes GStreamer" << std::endl; return -1;
    }

    g_object_set (G_OBJECT (source), "location", "/workspace/videos/impresora030.mp4", NULL);
    g_object_set (G_OBJECT (streammux), "width", 1920, "height", 1080, "batch-size", 1, "batched-push-timeout", 40000, NULL);
    g_object_set (G_OBJECT (pgie), "config-file-path", "/workspace/techint_epp/configs/config_infer_person.txt", NULL);
    
    g_object_set (G_OBJECT (tracker),
        "ll-lib-file", "/opt/nvidia/deepstream/deepstream/lib/libnvds_nvmultiobjecttracker.so",
        "ll-config-file", "/opt/nvidia/deepstream/deepstream/samples/configs/deepstream-app/config_tracker_NvDeepSORT.yml",
        "tracker-width", 640, "tracker-height", 384, NULL);

    g_object_set (G_OBJECT (tiler), "rows", 1, "columns", 1, "width", 1920, "height", 1080, NULL);
    g_object_set (G_OBJECT (nvvidconv), "nvbuf-memory-type", 0, "compute-hw", 1, NULL);
    g_object_set (G_OBJECT (sink), "sync", TRUE, NULL); 

    GstCaps *caps = gst_caps_from_string("video/x-raw, format=(string)BGR");
    g_object_set (G_OBJECT (capsfilter), "caps", caps, NULL); gst_caps_unref (caps);

    gst_bin_add_many (GST_BIN (pipeline), source, decoder, nvvidconv_pre, streammux, pgie, tracker, tiler, osd, nvvidconv, capsfilter, sink, NULL);
    
    g_signal_connect (G_OBJECT (decoder), "pad-added", G_CALLBACK (cb_decodebin_newpad), nvvidconv_pre);
    if (!gst_element_link (source, decoder)) return -1;

    GstPad *mux_sink_pad = gst_element_request_pad_simple (streammux, "sink_0");
    GstPad *conv_src_pad = gst_element_get_static_pad (nvvidconv_pre, "src");
    if (gst_pad_link (conv_src_pad, mux_sink_pad) != GST_PAD_LINK_OK) return -1;
    gst_object_unref (mux_sink_pad); gst_object_unref (conv_src_pad);

    if (!gst_element_link_many (streammux, pgie, tracker, tiler, osd, nvvidconv, capsfilter, sink, NULL)) return -1;

    GstPad *conv_src_pad_final = gst_element_get_static_pad (capsfilter, "src");
    gst_pad_add_probe (conv_src_pad_final, GST_PAD_PROBE_TYPE_BUFFER, analytics_src_pad_buffer_probe, NULL, NULL);
    gst_object_unref (conv_src_pad_final);

    std::cout << ">>> Pipeline Techint con Tracker y Sub-archivos Activo..." << std::endl;
    gst_element_set_state (pipeline, GST_STATE_PLAYING);
    g_main_loop_run (loop);

    gst_element_set_state (pipeline, GST_STATE_NULL);
    gst_object_unref (GST_OBJECT (pipeline)); g_main_loop_unref (loop);
    return 0;
}
