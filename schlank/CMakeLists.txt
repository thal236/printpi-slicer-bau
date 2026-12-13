# printpi-slicer: schlankes Kommandozeilenprogramm, linkt nur libslic3r (kein wxWidgets/GTK/OpenGL/ffmpeg).
# Wird von skripte/bauen.sh nach bs/src/printpi-slicer kopiert und per add_subdirectory eingebunden.
# Lizenz: AGPL-3.0 wie Bambu Studio.
add_executable(printpi-slicer printpi-slicer.cpp)
target_link_libraries(printpi-slicer libslic3r cereal ${CMAKE_DL_LIBS} -lstdc++ Threads::Threads)
