// Interfaccia del client HTTP usata da L0. Separata da IHttpServer (L1) di
// proposito: L0 usa solo questa, L1 aggiunge il server senza toccare l'invio.
#ifndef _LOCALSEND_IHTTP_CLIENT_H
#define _LOCALSEND_IHTTP_CLIENT_H

#include <functional>
#include <map>
#include <string>

namespace LocalSend {

// Callback di progresso a livello di byte: (bytesTrasferiti, byteTotali).
typedef std::function<void(long long, long long)> TransferProgressFn;

struct HttpResponse {
	int status = 0;
	std::map<std::string, std::string> headers; // chiavi in minuscolo
	std::string body;

	bool IsOk() const { return status >= 200 && status < 300; }
};

class IHttpClient {
public:
	virtual ~IHttpClient() {}

	// GET semplice con risposta in memoria. Usato dalla bacheca (L6) per
	// leggere lista e byte dei file pubblicati dai peer.
	virtual HttpResponse Get(const std::string& host, int port,
		const std::string& path) = 0;

	// GET con body scritto direttamente in 'filePath' (creato o
	// sovrascritto), a blocchi. Il file viene tenuto solo con risposta 2xx
	// completa; altrimenti e' cancellato. In HttpResponse il body e' vuoto.
	virtual HttpResponse GetToFile(const std::string& host, int port,
		const std::string& path, const std::string& filePath) = 0;

	// POST con body in memoria. 'path' include gia' l'eventuale query string.
	virtual HttpResponse Post(const std::string& host, int port,
		const std::string& path, const std::string& contentType,
		const std::string& body) = 0;

	// POST che invia in streaming il contenuto di un file come body.
	// 'progress' (opzionale) viene chiamato dopo ogni chunk inviato.
	virtual HttpResponse PostFile(const std::string& host, int port,
		const std::string& path, const std::string& contentType,
		const std::string& filePath,
		TransferProgressFn progress = nullptr) = 0;
};

// Codifica percentuale per i valori di query (sessionId, fileId, token, pin).
std::string UrlEncode(const std::string& s);

} // namespace LocalSend

#endif // _LOCALSEND_IHTTP_CLIENT_H
