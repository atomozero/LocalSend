// Orchestrazione del mittente (L0): prepare-upload -> upload -> cancel.
// Tiene sessionId + mappa fileId->token. La stessa nozione serve al ricevente
// in L1, lato opposto (li genera e li valida).
#ifndef _LOCALSEND_UPLOAD_SESSION_H
#define _LOCALSEND_UPLOAD_SESSION_H

#include <functional>
#include <string>
#include <vector>

#include "net/IHttpClient.h"
#include "protocol/Models.h"

namespace LocalSend {

struct FileOutcome {
	std::string fileId;
	std::string fileName;
	enum class Status { Sent, Rejected, Error } status = Status::Error;
	std::string detail;
};

struct SendReport {
	bool prepared = false;
	int prepareStatus = 0; // codice HTTP del prepare-upload
	std::string sessionId;
	std::vector<FileOutcome> files;
	bool AllSent() const;
};

class UploadSession {
public:
	UploadSession(IHttpClient& http, DeviceInfo info);

	// Callback di progresso: (byteInviati, byteTotaliSessione).
	typedef std::function<void(long long, long long)> ProgressFn;

	// Invia i file al ricevente host:port. 'pin' opzionale (vuoto = nessuno).
	// 'progress' viene chiamato durante l'invio con i byte trasferiti.
	// Prima del prepare-upload calcola lo sha256 di ogni file che non ce
	// l'ha (come l'app ufficiale): il ricevente puo' cosi' scartare un file
	// arrivato corrotto (422).
	SendReport Send(const std::string& host, int port,
		const std::vector<FileMetadata>& files,
		const std::string& pin = "",
		ProgressFn progress = nullptr);

private:
	void Cancel(const std::string& host, int port,
		const std::string& sessionId);

	IHttpClient& fHttp;
	DeviceInfo fInfo;
};

} // namespace LocalSend

#endif // _LOCALSEND_UPLOAD_SESSION_H
