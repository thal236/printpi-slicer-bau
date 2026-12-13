# printpi-slicer und printpi-schema: schlanke Kommandozeilenprogramme, linken nur libslic3r
# (kein wxWidgets/GTK/OpenGL/ffmpeg).
# Wird von skripte/bauen.sh nach bs/src/printpi-slicer kopiert und per add_subdirectory eingebunden.
# Lizenz: AGPL-3.0 wie Bambu Studio.
#
# libslic3r selbst (LogSink.cpp, NSVGUtils.cpp, bbs_3mf.cpp) braucht drei Dinge, die Bambu sonst über die GUI-Bibliothek
# dazulinkt. Sie sind GUI-frei und werden hier unverändert mitübersetzt:
#   slic3r/Utils/Http.cpp, slic3r/Utils/BBLUtil.cpp, nanosvg-Implementierung; dazu curl und OpenSSL (MD5, AES).
set(PRINTPI_HILFSQUELLEN
    nanosvg-impl.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../slic3r/Utils/Http.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../slic3r/Utils/BBLUtil.cpp
)
set(PRINTPI_LIBS libslic3r cereal libcurl OpenSSL::SSL OpenSSL::Crypto ${CMAKE_DL_LIBS} -lstdc++ Threads::Threads)

add_executable(printpi-slicer printpi-slicer.cpp vorschau.cpp ${PRINTPI_HILFSQUELLEN})
target_link_libraries(printpi-slicer ${PRINTPI_LIBS})

# printpi-schema: Einstellungs-Schema als JSON. Die Liste der wichtigen Einstellungen wird beim Konfigurieren
# als Text ins Programm eingebaut (keine Zusatzdatei zur Laufzeit nötig).
set(PRINTPI_LISTE ${CMAKE_CURRENT_SOURCE_DIR}/wichtige_einstellungen.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PRINTPI_LISTE})
file(READ ${PRINTPI_LISTE} PRINTPI_LISTE_TEXT)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/wichtige_einstellungen.h
    "// Erzeugt aus wichtige_einstellungen.txt – nicht von Hand ändern.\n"
    "static const char *WICHTIGE_EINSTELLUNGEN = R\"PPLISTE(${PRINTPI_LISTE_TEXT})PPLISTE\";\n")
add_executable(printpi-schema printpi-schema.cpp ${PRINTPI_HILFSQUELLEN})
target_include_directories(printpi-schema PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(printpi-schema ${PRINTPI_LIBS})
