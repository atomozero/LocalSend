// Client HTTP/1.1 su socket BSD con supporto TLS opzionale. Portabile e
// garantito su Haiku (-lnetwork). Usato dal mittente (L0) per inviare file a
// un ricevente LocalSend. Con EnableTls() si connette via HTTPS (necessario
// per i client moderni che richiedono TLS).
#ifndef _LOCALSEND_SOCKET_HTTP_CLIENT_H
#define _LOCALSEND_SOCKET_HTTP_CLIENT_H

#include "net/IHttpClient.h"

namespace LocalSend {

class SocketHttpClient : public IHttpClient {
public:
	SocketHttpClient();
	~SocketHttpClient();

	// Abilita TLS per tutte le connessioni successive. Crea internamente
	// un SSL_CTX client che accetta certificati self-signed (come da
	// protocollo LocalSend).
	void EnableTls();

	// Certificato client (mTLS) presentato da ogni client TLS creato da qui
	// in poi: quello dell'identita' del device, preso dal SSL_CTX server di
	// TlsIdentity. I client ufficiali recenti lo esigono nell'handshake e ne
	// confrontano lo SHA-256 con il fingerprint dichiarato (register,
	// prepare-upload). Da chiamare una volta all'avvio.
	static void SetClientIdentity(void* serverSslCtx);

	// Limita connect e ogni singola lettura/scrittura a 'ms' millisecondi
	// (0 = nessun limite, il default). Per sondare host che forse non
	// esistono, es. la scansione della sottorete.
	void SetTimeout(int ms) { fTimeoutMs = ms; }

	HttpResponse Get(const std::string& host, int port,
		const std::string& path) override;

	HttpResponse GetToFile(const std::string& host, int port,
		const std::string& path, const std::string& filePath) override;

	HttpResponse Post(const std::string& host, int port,
		const std::string& path, const std::string& contentType,
		const std::string& body) override;

	HttpResponse PostFile(const std::string& host, int port,
		const std::string& path, const std::string& contentType,
		const std::string& filePath,
		TransferProgressFn progress = nullptr) override;

private:
	// GET comune: con 'sink' il body di una risposta 2xx va al sink, a
	// blocchi, invece che in memoria.
	HttpResponse _Get(const std::string& host, int port,
		const std::string& path,
		const std::function<bool(const char*, size_t)>* sink);

	void* fSslCtx; // SSL_CTX*, nullptr se TLS disabilitato
	int fTimeoutMs = 0;
};

} // namespace LocalSend

#endif // _LOCALSEND_SOCKET_HTTP_CLIENT_H
