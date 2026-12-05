// Dove vivono i file di stato dell'app: ~/config/settings/LocalSend, la
// cartella impostazioni standard di Haiku (B_USER_SETTINGS_DIRECTORY).
// Condiviso da GUI e CLI. Usa solo la find_directory C di libroot, cosi'
// non serve libbe (il mittente CLI non la linka).
#ifndef _LOCALSEND_SETTINGS_PATHS_H
#define _LOCALSEND_SETTINGS_PATHS_H

#include <string>

namespace LocalSend {

// Identita' TLS del dispositivo (chiave privata e certificato, PEM),
// condivisa tra GUI e ricevente CLI: e' lo stesso dispositivo.
constexpr const char* kTlsKeyFile = "tls_key.pem";
constexpr const char* kTlsCertFile = "tls_cert.pem";

// ~/config/settings/LocalSend, creata se manca. In caso di errore ritorna
// "." (cartella corrente), il comportamento delle versioni precedenti.
std::string SettingsDir();

// Percorso di 'name' dentro SettingsDir().
std::string SettingsPath(const std::string& name);

// Migrazione dalla 1.5.x, che scriveva i file di stato relativi alla
// cartella corrente ("./localsend_settings", ...): lanciando dalla Deskbar
// o da Tracker finivano nella home. Se 'name' non esiste ancora nella
// cartella impostazioni e 'legacyName' si trova nella cartella corrente o
// nella home, lo sposta li'. Ritorna true se ha spostato qualcosa.
bool MigrateLegacyFile(const std::string& legacyName,
	const std::string& name);

} // namespace LocalSend

#endif // _LOCALSEND_SETTINGS_PATHS_H
