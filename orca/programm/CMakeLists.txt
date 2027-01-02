# printpi-slicer (Variante orca): schlankes Kommandozeilenprogramm, linkt nur libslic3r aus OrcaSlicer
# (kein wxWidgets/GTK/OpenGL/ffmpeg, kein curl). Wird von orca/skripte/bauen.sh nach os/src/printpi-slicer kopiert
# und per add_subdirectory eingebunden; vorschau.cpp/.hpp kommen dabei unverändert aus schlank/.
# Lizenz: AGPL-3.0 wie OrcaSlicer.
if (NOT DEFINED PRINTPI_VERSION)
    set(PRINTPI_VERSION "unbekannt")
endif ()
if (APPLE)
    set(PRINTPI_CXX_BIB -lc++)
    set(PRINTPI_LINK -Wl,-dead_strip)
else ()
    set(PRINTPI_CXX_BIB -lstdc++)
    set(PRINTPI_LINK -Wl,--as-needed)
endif ()
add_executable(printpi-slicer
    printpi-slicer.cpp
    vorschau.cpp
)
target_compile_definitions(printpi-slicer PRIVATE PRINTPI_VERSION="${PRINTPI_VERSION}" BOOST_ALL_NO_LIB BOOST_SYSTEM_USE_UTF8)
target_link_libraries(printpi-slicer libslic3r boost_libs cereal::cereal nanosvg nlohmann_json TBB::tbb
    ${CMAKE_DL_LIBS} ${PRINTPI_CXX_BIB} Threads::Threads)
# Orca übersetzt mit clang -Wall -Werror. Unser Programm und der Renderer aus schlank/ (dort mit gcc gebaut) sollen an
# einer neuen Warnung nicht scheitern: Warnungen bleiben sichtbar, brechen den Bau aber nicht ab.
target_compile_options(printpi-slicer PRIVATE -Wno-error)
# Nur Bibliotheken eintragen, aus denen wirklich etwas gebraucht wird. Ohne das hängt das Programm an libX11, das
# OpenCASCADE (Anzeige-Teil, hier nie benutzt) in seine Linkliste schreibt; ein Pi ohne Fenstersystem hat es nicht.
target_link_options(printpi-slicer PRIVATE ${PRINTPI_LINK})
