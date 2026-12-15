import sys
import gi
gi.require_version('Gst', '1.0')
from gi.repository import Gst, GLib

def bus_call(bus, message, loop):
    t = message.type
    if t == Gst.MessageType.EOS:
        print("Final del flujo de video (EOS)\n")
        loop.quit()
    elif t == Gst.MessageType.ERROR:
        err, debug = message.parse_error()
        print(f"Error detectado en GStreamer: {err}: {debug}\n")
        loop.quit()
    return True

def main():
    Gst.init(None)
    loop = GLib.MainLoop()

    # Creación de la tubería para Inferencia en Cascada (Personas -> Cascos)
    pipeline = Gst.Pipeline.new("jetson-cascos-pipeline")

    # Componentes para la captura y decodificación de la señal de red en vivo
    rtspsrc = Gst.ElementFactory.make("rtspsrc", "rtsp-source")
    rtph264depay = Gst.ElementFactory.make("rtph264depay", "h264-depay")
    h264parse = Gst.ElementFactory.make("h264parse", "h264-parse")
    nvv4l2decoder = Gst.ElementFactory.make("nvv4l2decoder", "nvv4l2-decoder")
    streammux = Gst.ElementFactory.make("nvstreammux", "stream-muxer")

    # Motores de inferencia de DeepStream (PGIE y SGIE)
    pgie = Gst.ElementFactory.make("nvinfer", "primary-nvinference")
    tracker = Gst.ElementFactory.make("nvtracker", "tracker")
    sgie_cascos = Gst.ElementFactory.make("nvinfer", "secondary-cascos-nvinference")

    # Procesamiento de imagen y renderizado en pantalla
    nvvidconv = Gst.ElementFactory.make("nvvideoconvert", "nvvideo-converter")
    nvosd = Gst.ElementFactory.make("nvdsosd", "nv-onscreendisplay")
    sink = Gst.ElementFactory.make("nveglglessink", "nv-video-sink")

    if not all([pipeline, rtspsrc, rtph264depay, h264parse, nvv4l2decoder, streammux, pgie, tracker, sgie_cascos, nvvidconv, nvosd, sink]):
        print("Error: No se pudieron construir todos los elementos de GStreamer. Revisa las variables de entorno.")
        sys.exit(1)

    # Configuración de propiedades del flujo RTSP (Modo TCP y Latencia)
    rtspsrc.set_property("location", "rtsp://UXSOLUTIONS:ADMUX2025@98.97.148.7:554/path/to/stream1")
    rtspsrc.set_property("select-rtp-protocol", 4)
    rtspsrc.set_property("latency", 200)

    # Configuración de memoria unificada compatible con arquitecturas Jetson
    streammux.set_property("width", 1920)
    streammux.set_property("height", 1080)
    streammux.set_property("batch-size", 1)
    streammux.set_property("live-source", 1)
    streammux.set_property("nvbuf-memory-type", 4) # NVBUF_MEM_SURFACE_ARRAY nativo

    # Enlace de las configuraciones de los modelos entrenados
    pgie.set_property("config-file-path", "/workspace/configs/config_infer_person.txt")
    sgie_cascos.set_property("config-file-path", "/workspace/configs/config_infer_cascos.txt")
    
    # Parámetros del Rastreador de objetos (Evita falsos positivos en el casco)
    tracker.set_property("ll-lib-file", "/opt/nvidia/deepstream/deepstream/lib/libnvds_nvmultiobjecttracker.so")
    tracker.set_property("ll-config-file", "/workspace/configs/config_tracker_NvDCF_perf.yml")
    tracker.set_property("tracker-width", 640)
    tracker.set_property("tracker-height", 384)

    sink.set_property("sync", 0)

    # Inyección de los plugins al Pipeline
    for elem in [rtspsrc, rtph264depay, h264parse, nvv4l2decoder, streammux, pgie, tracker, sgie_cascos, nvvidconv, nvosd, sink]:
        pipeline.add(elem)

    # Enlace dinámico del pad de red de la cámara IP
    def on_pad_added(src, up_pad):
        sink_pad = rtph264depay.get_static_pad("sink")
        if not sink_pad.is_linked():
            up_pad.link(sink_pad)

    rtspsrc.connect("pad-added", on_pad_added)

    # Conexión secuencial de la rama de decodificación
    rtph264depay.link(h264parse)
    h264parse.link(nvv4l2decoder)

    # Vinculación del decodificador al multiplexor de DeepStream
    sinkpad = streammux.get_request_pad("sink_0")
    srcpad = nvv4l2decoder.get_static_pad("src")
    srcpad.link(sinkpad)

    # Enlace de inferencia jerárquico: Stream -> Personas -> Tracker -> Cascos -> OSD -> Pantalla
    streammux.link(pgie)
    pgie.link(tracker)
    tracker.link(sgie_cascos)
    sgie_cascos.link(nvvidconv)
    nvvidconv.link(nvosd)
    nvosd.link(sink)

    # Monitor de eventos del sistema
    bus = pipeline.get_bus()
    bus.add_signal_watch()
    bus.connect("message", bus_call, loop)

    print("Iniciando pipeline con análisis de seguridad (Cascos) en custom_impl_person...")
    pipeline.set_state(Gst.State.PLAYING)
    try:
        loop.run()
    except KeyboardInterrupt:
        pass
    
    pipeline.set_state(Gst.State.NULL)

if __name__ == '__main__':
    main()
