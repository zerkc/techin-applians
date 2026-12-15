====================================================================
      TECHINT EPP - MANUAL DE OPERACIÓN MULTICÁMARA RTSP (v2.0)
====================================================================

ESTRUCTURA DE ARCHIVOS EN SRC/
--------------------------------------------------------------------
 * main.cpp         -> Pipeline GStreamer (2x RTSP H.265 por HW)
 * probes.hpp       -> Captura de buffers BGR de DeepStream
 * cooldown_manager.hpp -> Lógica de negocio (Tiempo y Cooldown por ID)
 * guardar_jpeg.hpp -> Compresión física a disco usando CPU/libjpeg

1. HACER UN BACKUP COMPLETO (Desde la Jetson Host)
--------------------------------------------------------------------
Ejecutar fuera del contenedor para resguardar código y configs:
tar -czvf /home/techint/backup_techint_epp_$(date +%Y%m%d).tar.gz /home/techint/proyectos_techint/techint_epp/src /home/techint/proyectos_techint/techint_epp/configs

2. LEVANTAR EL CONTENEDOR DOCKER (L4T PRODUCCIÓN)
--------------------------------------------------------------------
Si la Jetson se reinicia, levantar el entorno con:
xhost +
sudo docker run -it -u 0 --net=host --privileged --ipc=host \
  --runtime=nvidia \
  --gpus all \
  -e DISPLAY=$DISPLAY \
  -e XAUTHORITY=/tmp/.Xauthority \
  -v /tmp/.X11-unix:/tmp/.X11-unix \
  -v /home/techint/.Xauthority:/tmp/.Xauthority \
  -v /home/techint/proyectos_techint:/workspace \
  --name techint_deepstream_l4t_prod \
  nvcr.io/nvidia/deepstream-l4t:7.0-triton-multiarch

* Nota: Si el nombre ya está en uso, limpiar con:
sudo docker rm -f techint_deepstream_l4t_prod

3. REINGRESAR AL CONTENEDOR EN EJECUCIÓN
--------------------------------------------------------------------
Si el Docker ya está corriendo de fondo, entrar a la consola con:
docker exec -it techint_deepstream_l4t_prod bash

4. COMPILAR EL CÓDIGO (Dentro del Contenedor)
--------------------------------------------------------------------
cd /workspace/techint_epp

g++ -O3 -std=c++11 /workspace/techint_epp/src/main.cpp -o /workspace/techint_epp/src/techint_cpp_app \
  $(pkg-config --cflags --libs gstreamer-1.0 glib-2.0) \
  -I/opt/nvidia/deepstream/deepstream/sources/includes \
  -I/workspace/techint_epp/src \
  -L/opt/nvidia/deepstream/deepstream/lib/ \
  -lnvds_meta \
  -lnvdsgst_meta \
  -ljpeg

5. EJECUCIÓN DEL PROCESO EN PRODUCCIÓN
--------------------------------------------------------------------
* Ejecución Normal (Ver logs en vivo):
/workspace/techint_epp/src/techint_cpp_app

* Ejecución en Segundo Plano (Para cerrar la terminal y dejarlo corriendo):
nohup /workspace/techint_epp/src/techint_cpp_app > /workspace/techint_epp/events/output.log 2>&1 &

6. REGLAS DE NEGOCIO Y ADVERTENCIAS
--------------------------------------------------------------------
* Capturas: Se guardan en "/workspace/techint_epp/events/"
* Nomenclatura: CAMARA_[ID]_ID_[TRACKER_ID]_[AÑO][MES][DÍA]_[HORA][MIN][SEG].jpg
* Cooldown: Bloqueo de ráfagas individual de 180 segundos (3 minutos) por persona.
* Configuración de Cooldown: Se edita directamente en 'src/cooldown_manager.hpp'.
====================================================================
