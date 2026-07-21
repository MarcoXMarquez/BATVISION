#define NOMINMAX
#include <iostream>
#include <string>
#include <algorithm>
#include <windows.h>           // Para la comunicación Serial nativa en Windows
#include <sapi.h>              // API nativa de Voz de Windows (Text-to-Speech)
#include <k4a/k4a.hpp>        
#include <opencv2/opencv.hpp>
#include <chrono>   

#pragma comment(lib, "sapi.lib") // Vincula automáticamente la librería de voz en Visual Studio

// Función para configurar e inicializar el puerto COM en Windows
HANDLE inicializarSerial(std::string portName) {
    std::string fullPortName = "\\\\.\\" + portName;
    HANDLE hSerial = CreateFileA(fullPortName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

    if (hSerial == INVALID_HANDLE_VALUE) {
        std::cerr << "Error: No se pudo abrir el puerto serial " << portName << std::endl;
        return INVALID_HANDLE_VALUE;
    }

    DCB dcbSerialParams = { 0 };
    dcbSerialParams.DCBlength = sizeof(dcbSerialParams);
    if (!GetCommState(hSerial, &dcbSerialParams)) {
        std::cerr << "Error al obtener estado del puerto." << std::endl;
        return INVALID_HANDLE_VALUE;
    }

    dcbSerialParams.BaudRate = CBR_115200;
    dcbSerialParams.ByteSize = 8;
    dcbSerialParams.StopBits = ONESTOPBIT;
    dcbSerialParams.Parity = NOPARITY;

    if (!SetCommState(hSerial, &dcbSerialParams)) {
        std::cerr << "Error al configurar parámetros del puerto serial." << std::endl;
        return INVALID_HANDLE_VALUE;
    }

    COMMTIMEOUTS timeouts = { 0 };
    timeouts.ReadIntervalTimeout = 50;
    timeouts.ReadTotalTimeoutConstant = 50;
    timeouts.ReadTotalTimeoutMultiplier = 10;
    timeouts.WriteTotalTimeoutConstant = 50;
    timeouts.WriteTotalTimeoutMultiplier = 10;
    SetCommTimeouts(hSerial, &timeouts);

    return hSerial;
}


void hablar(ISpVoice* pVoice, const wchar_t* mensaje, std::chrono::steady_clock::time_point& ultimo, const std::chrono::seconds& intervalo) {
    auto ahora = std::chrono::steady_clock::now();
    if (ahora - ultimo >= intervalo) {
        pVoice->Speak(NULL, SPF_PURGEBEFORESPEAK, NULL);
        pVoice->Speak(mensaje, SPF_ASYNC, NULL);
        ultimo = ahora;
    }
}


void enviarComando(HANDLE hSerial, char comando) {
    DWORD bytesWritten;
    WriteFile(hSerial, &comando, 1, &bytesWritten, NULL);
}

int main() {
    
    if (FAILED(::CoInitialize(NULL))) {
        std::cerr << "Error al inicializar el entorno COM para la voz." << std::endl;
        return -1;
    }

    // Crear la instancia del motor de voz (SAPI)
    ISpVoice* pVoice = NULL;
    HRESULT hr = CoCreateInstance(CLSID_SpVoice, NULL, CLSCTX_INPROC_SERVER, IID_ISpVoice, (void**)&pVoice);
    if (FAILED(hr)) {
        std::cerr << "Advertencia: No se pudo inicializar el motor de voz de Windows." << std::endl;
    }

    // 1. Configurar puerto Serie con el ESP32 (Cambia 'COM3' si es necesario)
    HANDLE hSerial = inicializarSerial("COM3");
    if (hSerial == INVALID_HANDLE_VALUE) {
        if (pVoice) pVoice->Release();
        ::CoUninitialize();
        return -1;
    }
    Sleep(2000); // Esperar a que se estabilice la conexión serial

    // 2. Inicializar Azure Kinect
    k4a::device device = k4a::device::open(K4A_DEVICE_DEFAULT);
    k4a_device_configuration_t device_config = {};
    device_config.color_resolution = K4A_COLOR_RESOLUTION_720P;
    device_config.depth_mode = K4A_DEPTH_MODE_NFOV_UNBINNED;
    device_config.camera_fps = K4A_FRAMES_PER_SECOND_30;

    device.start_cameras(&device_config);
    std::cout << "Kinect y ESP32 conectados correctamente." << std::endl;

    int umbral_proximidad = 100; // 10 centímetros en milímetros
    auto ultimaDeteccion = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    const std::chrono::seconds intervaloDeteccion(1);
    auto ultimoMensajeVoz = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    const std::chrono::seconds intervaloVoz(2);

    while (true) {
        k4a::capture capture;
        if (!device.get_capture(&capture, std::chrono::milliseconds(K4A_WAIT_INFINITE))) {
            continue;
        }

        k4a::image depth_image = capture.get_depth_image();
        if (!depth_image) {
            continue;
        }

        int w = depth_image.get_width_pixels();
        int h = depth_image.get_height_pixels();
        uint16_t* depth_buffer = reinterpret_cast<uint16_t*>(depth_image.get_buffer());

        // Crear una matriz de OpenCV mapeando el buffer de profundidad (16 bits sin signo, 1 canal)
        cv::Mat mat_depth(h, w, CV_16UC1, depth_buffer);

        // Normalizar la imagen para visualización a color (Jet ColorMap)
        cv::Mat depth_8u;
        mat_depth.convertTo(depth_8u, CV_8UC1, 0.03);
        cv::Mat depth_color_image;
        cv::applyColorMap(depth_8u, depth_color_image, cv::COLORMAP_JET);

        // Dividir el ancho en 3 zonas verticales utilizando submatrices (ROIs)
        int tercio = w / 3;
        cv::Mat zona_izquierda = mat_depth(cv::Range::all(), cv::Range(0, tercio));
        cv::Mat zona_centro = mat_depth(cv::Range::all(), cv::Range(tercio, 2 * tercio));
        cv::Mat zona_derecha = mat_depth(cv::Range::all(), cv::Range(2 * tercio, w));

        // Calcular la distancia mínima en cada zona ignorando los valores en 0
        double dist_izq = 4000, dist_cen = 4000, dist_der = 4000;

        cv::Mat mask_izq = (zona_izquierda > 0);
        if (cv::countNonZero(mask_izq) > 0) cv::minMaxLoc(zona_izquierda, &dist_izq, NULL, NULL, NULL, mask_izq);

        cv::Mat mask_cen = (zona_centro > 0);
        if (cv::countNonZero(mask_cen) > 0) cv::minMaxLoc(zona_centro, &dist_cen, NULL, NULL, NULL, mask_cen);

        cv::Mat mask_der = (zona_derecha > 0);
        if (cv::countNonZero(mask_der) > 0) cv::minMaxLoc(zona_derecha, &dist_der, NULL, NULL, NULL, mask_der);

        // Determinar qué zona tiene el objeto más cercano
        double menor_distancia = std::min({ dist_izq, dist_cen, dist_der });

        // Cada segundo, activar solamente la zona que tenga el objeto mas cercano.
        auto ahora = std::chrono::steady_clock::now();
        if (ahora - ultimaDeteccion >= intervaloDeteccion) {
            ultimaDeteccion = ahora;

            if (menor_distancia < umbral_proximidad && menor_distancia == dist_izq) {
                enviarComando(hSerial, 'D');
                std::cout << "Enviado: I (Izquierda) - ROJO, distancia: "
                          << dist_izq << " mm" << std::endl;

                // Alertas de voz asíncronas (No detienen el programa mientras habla)
                if (pVoice) hablar(pVoice, L"Hay un obstáculo", ultimoMensajeVoz, intervaloVoz);
            }
            else if (menor_distancia < umbral_proximidad && menor_distancia == dist_cen) {
                enviarComando(hSerial, 'C');
                std::cout << "Enviado: C (Centro) - VERDE, distancia: "
                          << dist_cen << " mm" << std::endl;

                if (pVoice) hablar(pVoice, L"Hay un obstáculo", ultimoMensajeVoz, intervaloVoz);
            }
            else if (menor_distancia < umbral_proximidad && menor_distancia == dist_der) {
                enviarComando(hSerial, 'I');
                std::cout << "Enviado: D (Derecha) - AZUL, distancia: "
                          << dist_der << " mm" << std::endl;

                if (pVoice) hablar(pVoice, L"Hay un obstáculo", ultimoMensajeVoz, intervaloVoz);
            }
        }

        // --- CAPA DE COLOR TRANSLÚCIDA PARA CADA ZONA ---
        cv::Mat overlay = depth_color_image.clone();
        cv::rectangle(overlay, cv::Rect(0, 0, tercio, h), cv::Scalar(0, 0, 255), cv::FILLED);
        cv::rectangle(overlay, cv::Rect(tercio, 0, tercio, h), cv::Scalar(0, 255, 0), cv::FILLED);
        cv::rectangle(overlay, cv::Rect(2 * tercio, 0, w - 2 * tercio, h), cv::Scalar(255, 0, 0), cv::FILLED);
        cv::addWeighted(overlay, 0.15, depth_color_image, 0.85, 0, depth_color_image);

        // Dibujar las líneas divisorias en blanco
        cv::line(depth_color_image, cv::Point(tercio, 0), cv::Point(tercio, h), cv::Scalar(255, 255, 255), 2);
        cv::line(depth_color_image, cv::Point(2 * tercio, 0), cv::Point(2 * tercio, h), cv::Scalar(255, 255, 255), 2);

        // Añadir etiquetas de texto indicando los nombres y colores en pantalla
        cv::putText(depth_color_image, "IZQUIERDA (ROJO)", cv::Point(15, 30), cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(255, 255, 255), 1, cv::LINE_AA);
        cv::putText(depth_color_image, "CENTRO (VERDE)", cv::Point(tercio + 15, 30), cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(255, 255, 255), 1, cv::LINE_AA);
        cv::putText(depth_color_image, "DERECHA (AZUL)", cv::Point(2 * tercio + 15, 30), cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(255, 255, 255), 1, cv::LINE_AA);

        // Mostrar la ventana gráfica
        cv::imshow("Azure Kinect - Monitoreo de Zonas (C++)", depth_color_image);

        if (cv::waitKey(1) == 'q') {
            break;
        }
    }

    // Cerrar flujos y limpiar memoria de voz y cámara
    device.close();
    CloseHandle(hSerial);
    cv::destroyAllWindows();

    if (pVoice) {
        pVoice->Release();
        pVoice = NULL;
    }
    ::CoUninitialize();

    return 0;
}
