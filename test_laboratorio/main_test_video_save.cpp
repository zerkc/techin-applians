#include <gst/gst.h>
#include <glib.h>
#include <iostream>

#include "/workspace/techint_epp/test_laboratorio/componentes.hpp"
#include "/workspace/techint_epp/test_laboratorio/reglas_laboratorio.hpp"

static GMainLoop *loop = NULL;

int main (int argc, char *argv[]) {
    std::string video_path = "/workspace/videos/impresora030.mp4";
    gst_init(&argc, &argv);
    loop = g_main_loop_new(NULL, FALSE);

    GstElement *pipeline   = gst_pipeline_new("pipeline-techint-laboratorio-modular");
    GstElement *src        = gst_element_factory_make("filesrc", "file-source");
    GstElement *demux      = gst_element_factory_make("qtdemux", "qtdemux");
    GstElement *parse      = gst_element_factory_make("h264parse", "h264parse");
    GstElement *dec        = gst_element_factory_make("nvv4l2decoder", "nvv4l2decoder");
    GstElement *streammux  = gst_element_factory_make("nvstreammux", "streammux");
    GstElement *pgie       = gst_element_factory_make("nvinfer", "primary-gie");
    GstElement *tracker    = gst_element_factory_make("nvtracker", "tracker_techint");
    GstElement *sgie1      = gst_element_factory_make("nvinfer", "secondary-gie-cascos");
    GstElement *sgie2      = gst_element_factory_make("nvinfer", "secondary-gie-mangas");
    GstElement *tiler      = gst_element_factory_make("nvmultistreamtiler", "tiler");
    GstElement *osd        = gst_element_factory_make("nvdsosd", "osd");
    GstElement *nvvidconv  = gst_element_factory_make("nvvideoconvert", "nvvidconv");
    GstElement *capsfilter = gst_element_factory_make("capsfilter", "capsfilter");
    GstElement *sink       = gst_element_factory_make("fakesink", "sink");

    // Sintonizamos pasándole el nvviddonv al módulo de hardware de Christian
    configurar_gstreamer_hardware(src, streammux, pgie, sgie1, sgie2, tracker, nvvidconv, sink, video_path);

    GstCaps *caps = gst_caps_from_string("video/x-raw, format=(string)BGR");
    g_object_set(G_OBJECT(capsfilter), "caps", caps, NULL); gst_caps_unref(caps);

    gst_bin_add_many(GST_BIN(pipeline), src, demux, parse, dec, streammux, pgie, tracker, sgie1, sgie2, tiler, osd, nvvidconv, capsfilter, sink, NULL);
    gst_element_link_many(parse, dec, NULL);

    g_signal_connect(demux, "pad-added", G_CALLBACK(+[](GstElement *s, GstPad *pad, gpointer d) {
        GstElement *p = (GstElement *)d; GstPad *sp = gst_element_get_static_pad(p, "sink");
        if (!gst_pad_is_linked(sp)) gst_pad_link(pad, sp); gst_object_unref(sp);
    }), parse);

    gst_element_link_pads(src, "src", demux, "sink");
    GstPad *ms0 = gst_element_request_pad_simple(streammux, "sink_0");
    GstPad *ds1 = gst_element_get_static_pad(dec, "src");
    gst_pad_link(ds1, ms0); gst_object_unref(ms0); gst_object_unref(ds1);

    gst_element_link_many(streammux, pgie, tracker, sgie1, sgie2, tiler, osd, nvvidconv, capsfilter, sink, NULL);

    GstBus *bus = gst_pipeline_get_bus(GST_PIPELINE(pipeline));
    gst_bus_add_signal_watch(bus);
    g_signal_connect(G_OBJECT(bus), "message::eos", G_CALLBACK(+[](GstBus *b, GstMessage *m, gpointer d) { g_main_loop_quit(loop); }), NULL);
    gst_object_unref(bus);

    GstPad *csp = gst_element_get_static_pad(capsfilter, "src");
    gst_pad_add_probe(csp, GST_PAD_PROBE_TYPE_BUFFER, probe_laboratorio_video_real, NULL, NULL); gst_object_unref(csp);

    std::cout << "🚀 [LABORATORIO MODULAR] Analizando video cuadro por cuadro con bypass de GPU..." << std::endl;
    gst_element_set_state(pipeline, GST_STATE_PLAYING); g_main_loop_run(loop);

    gst_element_set_state(pipeline, GST_STATE_NULL); gst_object_unref(GST_OBJECT(pipeline)); g_main_loop_unref(loop);
    std::cout << "✅ Test modular finalizado con éxito. Control devuelto al prompt." << std::endl;
    return 0;
}
