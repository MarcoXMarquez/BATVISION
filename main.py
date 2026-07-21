import cv2
import serial
import time
import numpy as np
import pykinect_azure as pykinect

# 1. Configurar puerto Serie con el ESP32
# Asegúrate de cambiar 'COM3' por el puerto correcto de tu laptop
arduino = serial.Serial(port='COM3', baudrate=115200, timeout=0.1)
time.sleep(2) # Esperar a que se estabilice la conexión

# 2. Inicializar Azure Kinect
pykinect.initialize_libraries()
device_config = pykinect.default_configuration
device_config.color_resolution = pykinect.K4A_COLOR_RESOLUTION_720P
device_config.depth_mode = pykinect.K4A_DEPTH_MODE_NFOV_UNBINNED

device = pykinect.start_device(config=device_config)
print("Kinect y ESP32 conectados correctamente.")

ultimo_comando = ""
while True:
    # 1. Capturar el handle nativo del Kinect
    capture_handle = device.get_capture()

    # 2. Envolver el handle nativo pasándole la calibración del dispositivo
    capture = pykinect.Capture(capture_handle, device.calibration)

    if capture is None:
        continue

    # 3. pykinect_azure devuelve una tupla: (True/False, matriz_numpy)
    ret, depth_image = capture.get_depth_image()

    if not ret or depth_image is None:
        continue

    # Normalizar la imagen de profundidad para poder procesarla con OpenCV
    depth_color_image = cv2.applyColorMap(cv2.convertScaleAbs(depth_image, alpha=0.03), cv2.COLORMAP_JET)
    h, w, _ = depth_color_image.shape

    # Dividir el ancho en 3 zonas verticales (Izquierda, Centro, Derecha)
    tercio = w // 3
    zona_izquierda = depth_image[:, :tercio]
    zona_centro = depth_image[:, tercio:2*tercio]
    zona_derecha = depth_image[:, 2*tercio:]

    # Calcular la distancia promedio u objeto más cercano en cada zona (ignorando ceros)
    dist_izq = np.min(zona_izquierda[zona_izquierda > 0]) if np.any(zona_izquierda > 0) else 4000
    dist_cen = np.min(zona_centro[zona_centro > 0]) if np.any(zona_centro > 0) else 4000
    dist_der = np.min(zona_derecha[zona_derecha > 0]) if np.any(zona_derecha > 0) else 4000

    # Determinar qué zona tiene el objeto más cercano (a menos de 1 metro / 1000mm)
    umbral_proximidad = 1000 
    menor_distancia = min(dist_izq, dist_cen, dist_der)

    if menor_distancia < umbral_proximidad:
        if menor_distancia == dist_izq and ultimo_comando != 'I':
            arduino.write(b'I')
            ultimo_comando = 'I'
            print("Enviado: I (Izquierda)")
        elif menor_distancia == dist_cen and ultimo_comando != 'C':
            arduino.write(b'C')
            ultimo_comando = 'C'
            print("Enviado: C (Centro)")
        elif menor_distancia == dist_der and ultimo_comando != 'D':
            arduino.write(b'D')
            ultimo_comando = 'D'
            print("Enviado: D (Derecha)")

    # Dibujar líneas divisorias en la pantalla para visualización
    cv2.line(depth_color_image, (tercio, 0), (tercio, h), (255, 255, 255), 2)
    cv2.line(depth_color_image, (2*tercio, 0), (2*tercio, h), (255, 255, 255), 2)
    
    cv2.imshow('Azure Kinect - Monitoreo de Zonas', depth_color_image)

    if cv2.waitKey(1) & 0xFF == ord('q'):
        break

device.close()
arduino.close()
cv2.destroyAllWindows()
