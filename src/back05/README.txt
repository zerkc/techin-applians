====================================================================
      TECHINT EPP - MANUAL DE OPERACIÓN MULTICÁMARA RTSP (v3.0)
====================================================================

Novedad v3.0: Se implementó un flujo híbrido ultra-estable. El sistema
inspecciona al personal mediante el tracker, y SI Y SOLO SI se detecta
una infracción (sin casco o manga corta), guarda el recorte en el disco 
duro y lo convierte a una cadena Base64 100% CRUDA (sin prefijos) de un 
archivo JPEG real. Esto evita falsos positivos y no satura Azure.

ESTRUCTURA DE ARCHIVOS EN SRC/
--------------------------------------------------------------------
 * main.cpp             -> Pipeline GStreamer (2x RTSP H.265 por HW)
 * probes.hpp           -> Captura de personas, filtro estricto de EPP,
                           visualización de alarmas e indicadores Base64.
 * cooldown_manager.hpp -> Lógica de negocio (Cooldown de 3 min por ID)
 * guardar_jpeg.hpp     -> Compresión física a disco usando CPU/libjpeg
 * azure_iot_manager.hpp-> Módulo de conexión y envío de telemetría cURL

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
  -I/workspace/techint_epp/src \
  -I/opt/nvidia/deepstream/deepstream/sources/includes \
  -L/opt/nvidia/deepstream/deepstream/lib/ \
  -lnvds_meta \
  -lnvdsgst_meta \
  -ljpeg \
  -lcurl \
  -lcrypto

5. EJECUCIÓN DEL PROCESO EN PRODUCCIÓN
--------------------------------------------------------------------
* Ejecución Normal (Ver logs en vivo e indicadores visuales):
/workspace/techint_epp/src/techint_cpp_app

* Indicadores en pantalla:
  - [TRACKING]: Monitoreo constante de IDs en la escena.
  - 🚨 [ALARMA EPP DISPARADA]: Cartel masivo en terminal ante faltas.

* Ejecución en Segundo Plano (Para cerrar la terminal de forma segura):
nohup /workspace/techint_epp/src/techint_cpp_app > /workspace/techint_epp/events/output.log 2>&1 &

6. REGLAS DE NEGOCIO Y ADVERTENCIAS
--------------------------------------------------------------------
* Capturas: Se guardan en "/workspace/techint_epp/events/"
* Filtro de Alerta: Solo se genera envío si el SGIE de Cascos (UID 2) 
  o el SGIE de Mangas (UID 3) reportan la clase de infracción (ID 1).
* Telemetría Azure: Se envía la cadena Base64 limpia. Inicia con caracteres 
  típicos de JPEG (ej. /9j/...).
* Integración Email: El receptor debe concatenar el prefijo en su código 
  HTML si requiere renderizado directo: data:image/jpeg;base64,[STRING_AZURE]
* Cooldown: Bloqueo de ráfagas individual de 180 segundos (3 minutos).
====================================================================
