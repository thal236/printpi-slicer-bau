# printpi-slicer: schlankes Kommandozeilenprogramm, linkt nur libslic3r (kein wxWidgets/GTK/OpenGL/ffmpeg).
# Wird von skripte/bauen.sh nach bs/src/printpi-slicer kopiert und per add_subdirectory eingebunden.
# Lizenz: AGPL-3.0 wie Bambu Studio.
#
# libslic3r selbst (LogSink.cpp, NSVGUtils.cpp, bbs_3mf.cpp) braucht drei Dinge, die Bambu sonst über die GUI-Bibliothek
# dazulinkt. Sie sind GUI-frei und werden hier unverändert mitübersetzt:
#   slic3r/Utils/Http.cpp, slic3r/Utils/BBLUtil.cpp, nanosvg-Implementierung; dazu curl und OpenSSL (MD5, AES).
add_executable(printpi-slicer
    printpi-slicer.cpp
    vorschau.cpp
    duesen.cpp
    bericht.cpp
    nanosvg-impl.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../slic3r/Utils/Http.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../slic3r/Utils/BBLUtil.cpp
)
target_link_libraries(printpi-slicer libslic3r cereal libcurl OpenSSL::SSL OpenSSL::Crypto
    ${CMAKE_DL_LIBS} -lstdc++ Threads::Threads)
