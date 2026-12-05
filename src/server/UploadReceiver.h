// Corpo di un POST /upload ricevuto in streaming, condiviso da GUI e CLI:
// i byte vanno dal socket al disco a blocchi (FileSink), con lo SHA-256
// calcolato strada facendo. Niente copia del file in memoria.
#ifndef _LOCALSEND_UPLOAD_RECEIVER_H
#define _LOCALSEND_UPLOAD_RECEIVER_H

#include <string>

#include "net/IHttpServer.h"
#include "protocol/Models.h"
#include "server/FileSink.h"

namespace LocalSend {

struct UploadOutcome {
	// Codice HTTP da rispondere: 200 ricevuto e salvato, 422 checksum
	// sha256 non valido (file scartato), 400 body incompleto, 500 errore
	// di scrittura.
	int status = 500;
	std::string path;    // percorso finale (solo se status == 200)
	long long bytes = 0; // byte ricevuti
	std::string error;   // dettaglio leggibile se status != 200
};

// Riceve il body di un upload gia' validato (UploadStatus == 0) e lo
// salva come meta.fileName. Se meta.sha256 e' presente, il file e' tenuto
// solo se corrisponde. sender: chi lo manda, per gli attributi BFS.
UploadOutcome ReceiveUpload(const FileSink& sink, const FileMetadata& meta,
	const DeviceInfo& sender, long long contentLength,
	const BodyReader& read);

} // namespace LocalSend

#endif // _LOCALSEND_UPLOAD_RECEIVER_H
