# printpi-slicer: schlankes Kommandozeilenprogramm, linkt nur libslic3r (kein wxWidgets/GTK/OpenGL/ffmpeg).
# Wird von skripte/bauen.sh nach bs/src/printpi-slicer kopiert und per add_subdirectory eingebunden.
# Lizenz: AGPL-3.0 wie Bambu Studio.
# libslic3r braucht drei Teile, die im Original in der GUI-Bibliothek liegen, selbst aber keine GUI nutzen:
#   Http + BBLUtil (LogSink: Hochladen/Verschlüsseln von Protokollen), nanosvg (SVG laden), dazu OpenSSL (MD5) und curl.
add_executable(printpi-slicer
    printpi-slicer.cpp
    nanosvg_impl.cpp
    ${CMAKE_SOURCE_DIR}/src/slic3r/Utils/Http.cpp
    ${CMAKE_SOURCE_DIR}/src/slic3r/Utils/BBLUtil.cpp)
target_include_directories(printpi-slicer PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/slic3r/Utils)
target_link_libraries(printpi-slicer libslic3r cereal libcurl OpenSSL::SSL OpenSSL::Crypto
    ${CMAKE_DL_LIBS} -lstdc++ Threads::Threads)
