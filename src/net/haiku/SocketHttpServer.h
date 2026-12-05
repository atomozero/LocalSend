// Server HTTP/1.1 su socket BSD con supporto TLS opzionale, realizza
// IHttpServer. Portabile e garantito su Haiku (-lnetwork). Ogni connessione
// ha il suo thread (al massimo kMaxConnections insieme): un handler lento,
// per esempio un prepare-upload in attesa che l'utente accetti, non blocca
// /register, /info e gli upload paralleli. Gli handler devono quindi essere
// thread-safe. In L3 viene usato con TLS self-signed per soddisfare i
// client che richiedono HTTPS.
#ifndef _LOCALSEND_SOCKET_HTTP_SERVER_H
#define _LOCALSEND_SOCKET_HTTP_SERVER_H

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <string>

#include "net/IHttpServer.h"

namespace LocalSend {

class SocketHttpServer : public IHttpServer {
public:
	SocketHttpServer() {}
	virtual ~SocketHttpServer();

	// Abilita TLS. Va chiamato prima di Start(). ctx e' un SSL_CTX* (passato
	// come void* per evitare l'include di OpenSSL nell'header).
	void EnableTls(void* sslCtx);

	// Callback di progresso body (opzionale): chiamato durante la lettura
	// del body per le richieste con content-length. (byteLetti, byteTotali).
	// Con connessioni parallele arriva da piu' thread, per richiesta.
	typedef std::function<void(long long, long long)> BodyProgressFn;
	void SetBodyProgressFn(BodyProgressFn fn);

	void Route(const std::string& method, const std::string& path,
		Handler handler) override;
	void RouteStream(const std::string& method, const std::string& path,
		StreamHandler handler) override;
	bool Start(int port) override;
	void Run() override;
	// Chiude l'ascolto, interrompe le connessioni aperte e aspetta che i
	// loro handler finiscano.
	void Stop() override;

	// Fa uscire Run() senza aspettare nessuno. Sicura in un gestore di
	// segnale (solo un flag atomico e shutdown); dopo, dal thread normale,
	// va comunque chiamato Stop().
	void Interrupt();

	static const int kMaxConnections = 16;

private:
	void HandleConnection(int clientFd, const char* clientHost);

	std::atomic<int> fListenFd{-1};
	std::atomic<bool> fRunning{false};
	std::mutex fConnMtx;
	std::condition_variable fConnCv;
	std::set<int> fClients; // connessioni aperte (thread attivi)
	void* fSslCtx = nullptr;
	BodyProgressFn fBodyProgress;
	std::map<std::string, Handler> fRoutes; // chiave: "METODO PATH"
	std::map<std::string, StreamHandler> fStreamRoutes; // idem
};

} // namespace LocalSend

#endif // _LOCALSEND_SOCKET_HTTP_SERVER_H
