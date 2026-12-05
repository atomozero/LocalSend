// Scrittura su disco dei file ricevuti (L1). Sicurezza minima ma reale:
// - sanifica il nome (niente componenti di path, niente "..": si scrive SOLO
//   dentro la cartella di destinazione);
// - scrive su un file ".part" e rinomina a fine upload, cosi' un upload
//   interrotto non lascia un file dall'aspetto valido;
// - evita di sovrascrivere file esistenti (aggiunge un suffisso numerico);
// - scrive a blocchi (Open/Write/Commit): un file grande non passa mai
//   interamente dalla memoria;
// - a fine ricezione applica tipo MIME, data di modifica originale e gli
//   attributi BFS "LocalSend:*" (mittente, fingerprint, data di arrivo),
//   ricercabili con una query di Tracker.
#ifndef _LOCALSEND_FILE_SINK_H
#define _LOCALSEND_FILE_SINK_H

#include <cstdio>
#include <ctime>
#include <string>

namespace LocalSend {

// Attributi BFS scritti sui file ricevuti. "LocalSend:sender" e' anche
// indicizzato sul volume, quindi una query di Tracker trova per esempio
// tutti i file arrivati da un certo dispositivo.
constexpr const char* kAttrSender = "LocalSend:sender";
constexpr const char* kAttrFingerprint = "LocalSend:fingerprint";
constexpr const char* kAttrReceived = "LocalSend:received";

// Metadati di un file ricevuto, applicati da Commit.
struct ReceivedFileInfo {
	std::string mimeType;          // vuoto = non impostare
	time_t modified = 0;           // data originale (0 = lascia quella di ora)
	std::string senderAlias;       // vuoto = attributo omesso
	std::string senderFingerprint; // vuoto = attributo omesso
};

// File in arrivo, tra Open e Commit/Abort.
struct IncomingFile {
	FILE* file = nullptr;
	std::string name;     // nome sanificato richiesto
	std::string partPath; // file temporaneo ".part"
	long long written = 0;
};

class FileSink {
public:
	explicit FileSink(std::string destDir);

	// Crea la cartella di destinazione se manca. false su errore.
	bool EnsureDir(std::string* err = nullptr) const;

	// Apre "<destDir>/<nome sanificato>.part" per una ricezione a blocchi.
	bool Open(const std::string& fileName, IncomingFile* in,
		std::string* err = nullptr) const;
	// Accoda un blocco. false su errore di scrittura (disco pieno, ...).
	bool Write(IncomingFile* in, const char* data, size_t len) const;
	// Chiude, rinomina al nome finale libero e applica 'info'. In outPath
	// il percorso finale. Su errore il .part viene cancellato.
	bool Commit(IncomingFile* in, const ReceivedFileInfo& info,
		std::string* outPath = nullptr, std::string* err = nullptr) const;
	// Interrompe la ricezione e cancella il .part.
	void Abort(IncomingFile* in) const;

	// Nome-file sicuro: solo il basename, mai vuoto/"."/"..".
	static std::string Sanitize(const std::string& fileName);

	const std::string& Dir() const { return fDestDir; }

	// Cambia la cartella di destinazione (per le impostazioni).
	void SetDir(const std::string& dir);

private:
	// Percorso libero in destDir per 'name' (aggiunge -1, -2... se occupato).
	std::string UniquePath(const std::string& name) const;

	std::string fDestDir;
};

} // namespace LocalSend

#endif // _LOCALSEND_FILE_SINK_H
