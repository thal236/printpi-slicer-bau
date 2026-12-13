# printpi-slicer: schlankes Kommandozeilenprogramm, linkt nur libslic3r (kein wxWidgets/GTK/OpenGL/ffmpeg, kein Netz).
# Wird von skripte/bauen.sh nach bs/src/printpi-slicer kopiert und per add_subdirectory eingebunden.
# Lizenz: AGPL-3.0 wie Bambu Studio.
# libslic3r verweist auf Teile, die im Original in der GUI-Bibliothek liegen:
#   Http + BBL_Encrypt (LogSink, verschlüsselte Protokolle) -> ohne_netz.cpp: leere Platzhalter, kein curl.
#   nanosvg (SVG laden) -> nanosvg_impl.cpp.  MD5 (3MF) -> OpenSSL::Crypto.
add_executable(printpi-slicer printpi-slicer.cpp nanosvg_impl.cpp ohne_netz.cpp)
target_include_directories(printpi-slicer PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/slic3r/Utils)
target_link_libraries(printpi-slicer libslic3r cereal OpenSSL::Crypto ${CMAKE_DL_LIBS} -lstdc++ Threads::Threads)
