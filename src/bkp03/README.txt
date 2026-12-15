====================================================================
      TECHINT EPP - MANUAL DE OPERACIÓN MULTICÁMARA RTSP
====================================================================

1. HACER UN BACKUP COMPLETO (Desde la Jetson Host)
--------------------------------------------------------------------
Ejecutar fuera del contenedor para resguardar código y configs:
tar -czvf /home/techint/backup_techint_epp_$(date +%Y%m%d).tar.gz /home/techint/proyectos_techint/techint_epp/src /home/techint/proyectos_techint/techint_epp/configs

2. LEVANTAR EL CONTENEDOR DOCKER
--------------------------------------------------------------------
Si la Jetson se reinicia, levantar el entorno de producción con:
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
Posicionarse en la carpeta raíz:
cd /workspace/techint_epp

Ejecutar el comando de compilación nativa (crea el binario en src/):
g++ -O3 -std=c++11 /workspace/techint_epp/src/main.cpp -o /workspace/techint_epp/src/techint_cpp_app \
  $(pkg-config --cflags --libs gstreamer-1.0 glib-2.0) \
  -I/opt/nvidia/deepstream/deepstream/sources/includes \
  -I/workspace/techint_epp/src \
  -L/opt/nvidia/deepstream/deepstream/lib/ \
  -lnvds_meta \
  -lnvdsgst_meta \
  -ljpeg \
  -lcurl

5. CORRER EL PROCESO EN PRODUCCIÓN
--------------------------------------------------------------------
Lanzar el flujo dual H.265 RTSP en vivo:
/workspace/techint_epp/src/techint_cpp_app

6. VERIFICACIÓN DE RESULTADOS Y ADVERTENCIAS
--------------------------------------------------------------------
* Capturas Locales: Se guardan en "/workspace/techint_epp/events/"
* Tagueo de Origen: Prefijo CAMARA_0_ (Puerto 555) y CAMARA_1_ (Puerto 556)
* Azure IoT Hub: Monitorear el log "[AZURE SUCCESS]" en la terminal.
* Token SAS: Recordar renovar el 'AZURE_SAS_TOKEN' dentro de 'src/probes.hpp' si expira.
====================================================================
