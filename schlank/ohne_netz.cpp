// Platzhalter ohne Netz und ohne Verschlüsselung (printpi, AGPL-3.0 wie Bambu Studio).
// libslic3r/LogSink.cpp verweist auf Http (Schlüssel für verschlüsselte Protokolle von einem Bambu-Server holen)
// und auf BBL_Encrypt. Beim Slicen wird beides nie gebraucht. Hier steht bewusst KEIN Netzcode:
// Http tut nichts, Verschlüsselung meldet "nicht verfügbar". Damit enthält printpi-slicer keinen Internetzugriff.
#include "Http.hpp"
#include "BBLUtil.hpp"

namespace Slic3r {

struct Http::priv {};

Http::Http(const std::string &) : p(nullptr) {}
Http::~Http() = default;
Http Http::get(std::string url) { return Http(url); }
Http& Http::timeout_max(long) { return *this; }
Http& Http::on_complete(CompleteFn) { return *this; }
Http& Http::on_error(ErrorFn) { return *this; }
void Http::perform_sync() {}  // nichts senden, nichts empfangen

bool BBL_Encrypt::AES256CBC_Encrypt(unsigned char*, unsigned, unsigned char*, unsigned& out_len,
                                    const std::string&, const std::string&) { out_len = 0; return false; }
bool BBL_Encrypt::AES256CBC_Decrypt(unsigned char*, unsigned, unsigned char*, unsigned& out_len,
                                    const std::string&, const std::string&) { out_len = 0; return false; }

} // namespace Slic3r
