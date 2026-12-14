cmake_minimum_required(VERSION 3.21)
project(Marrow VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg)

set(ONNXRUNTIME_ROOT "${CMAKE_SOURCE_DIR}/third_party/onnxruntime")
set(ONNXRUNTIME_INCLUDE_DIR "${ONNXRUNTIME_ROOT}/include")
set(ONNXRUNTIME_LIB "${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib")
set(ONNXRUNTIME_DLL "${ONNXRUNTIME_ROOT}/lib/onnxruntime.dll")
set(ONNXRUNTIME_PROVIDERS_DLL "${ONNXRUNTIME_ROOT}/lib/onnxruntime_providers_shared.dll")

add_executable(Marrow WIN32
    assets/app.rc
    src/main.cpp
    src/Models.h
    src/TokenEstimator.h
    src/Icons.h
    src/Theme.h
    src/LayoutAnalyzer.h
    src/LayoutAnalyzer.cpp
    src/DocumentExporter.h
    src/DocumentExporter.cpp
    src/PdfRenderer.h
    src/PdfRenderer.cpp
    src/DocxConverter.h
    src/DocxConverter.cpp
    src/PpOcrV6Engine.h
    src/PpOcrV6Engine.cpp
    src/OcrBridge.h
    src/OcrBridge.cpp
    src/ImageInspector.h
    src/ImageInspector.cpp
    src/CursorFieldWidget.h
    src/CursorFieldWidget.cpp
    src/MainWindow.h
    src/MainWindow.cpp
)

target_include_directories(Marrow PRIVATE
    "${ONNXRUNTIME_INCLUDE_DIR}"
)

target_link_libraries(Marrow PRIVATE
    Qt6::Core
    Qt6::CorePrivate
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    "${ONNXRUNTIME_LIB}"
    windowsapp
)

# Copy ONNX Runtime DLLs next to the built executable
add_custom_command(TARGET Marrow POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${ONNXRUNTIME_DLL}"
        "$<TARGET_FILE_DIR:Marrow>/onnxruntime.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${ONNXRUNTIME_PROVIDERS_DLL}"
        "$<TARGET_FILE_DIR:Marrow>/onnxruntime_providers_shared.dll"
)
