// localsend-receive: ricevente LocalSend con HTTPS, scoperta automatica e
// conferma interattiva (L3). Alza un server HTTPS, si annuncia in LAN via
// multicast UDP, e chiede conferma all'utente prima di accettare i file.
//
//   localsend-receive [--dir CARTELLA] [--port PORTA] [--alias NOME]
//                     [--pin PIN] [--auto]
//
// Opzioni:
//   --pin PIN     Richiede questo PIN al mittente (401 se errato/assente)
//   --auto        Accetta automaticamente senza chiedere conferma
//
// Esempio:
//   localsend-receive --dir /boot/home/Downloads --pin 1234

#include <signal.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include "app/SettingsPaths.h"
#include "net/MulticastAnnouncer.h"
#include "net/TlsContext.h"
#include "net/haiku/SocketHttpServer.h"
#include "protocol/Constants.h"
#include "protocol/Fingerprint.h"
#include "protocol/Models.h"
#include "server/FileSink.h"
#include "server/ReceiveSession.h"
#include "server/UploadReceiver.h"

using namespace LocalSend;

namespace {

SocketHttpServer* gServer = nullptr;

void
OnSignal(int)
{
	// Solo Interrupt: Stop aspetta i thread e non e' sicura qui. Il
	// thread principale, uscito da Run, chiama Stop.
	if (gServer)
		gServer->Interrupt();
}


void
Usage(const char* argv0)
{
	fprintf(stderr,
		"uso: %s [--dir CARTELLA] [--port PORTA] [--alias NOME] "
		"[--pin PIN] [--auto]\n",
		argv0);
}


// Chiede conferma all'utente su stdin. Ritorna true se accetta.
bool
AskConfirmation(const IncomingPrepareUpload& in)
{
	printf("\nRichiesta da \"%s\" (%s): %zu file\n",
		in.sender.alias.c_str(), in.sender.deviceType.c_str(),
		in.files.size());
	for (const auto& f : in.files) {
		printf("  - %s (%lld byte, %s)\n", f.fileName.c_str(), f.size,
			f.fileType.c_str());
	}
	printf("Accettare? [s/n] ");
	fflush(stdout);

	char buf[16] = {};
	if (!fgets(buf, sizeof(buf), stdin))
		return false;
	return buf[0] == 's' || buf[0] == 'S'
		|| buf[0] == 'y' || buf[0] == 'Y';
}

} // namespace


int
main(int argc, char** argv)
{
	// Log a riga: cosi' l'output compare subito anche se rediretto su file
	// (un server gira a lungo; senza, il buffer a blocchi nasconde i log).
	setvbuf(stdout, nullptr, _IOLBF, 0);

	signal(SIGPIPE, SIG_IGN); // niente crash se il peer chiude a meta' upload
	signal(SIGINT, OnSignal);
	signal(SIGTERM, OnSignal);

	std::string destDir = "/boot/home/Downloads";
	int port = kDefaultPort;
	std::string alias = "Haiku Box";
	std::string requiredPin;
	bool autoAccept = false;

	for (int i = 1; i < argc; ++i) {
		std::string a = argv[i];
		if (a == "--dir" && i + 1 < argc) {
			destDir = argv[++i];
		} else if (a == "--port" && i + 1 < argc) {
			port = atoi(argv[++i]);
		} else if (a == "--alias" && i + 1 < argc) {
			alias = argv[++i];
		} else if (a == "--pin" && i + 1 < argc) {
			requiredPin = argv[++i];
		} else if (a == "--auto") {
			autoAccept = true;
		} else {
			Usage(argv[0]);
			return 2;
		}
	}

	// Certificato TLS self-signed (HTTPS richiesto dai client moderni).
	// Identita' persistente in ~/config/settings/LocalSend, la stessa della
	// GUI: il fingerprint non cambia tra un avvio e l'altro.
	TlsIdentity tls = LoadOrCreateTls(SettingsPath(kTlsKeyFile),
		SettingsPath(kTlsCertFile), "localsend");
	if (!tls.ctx) {
		fprintf(stderr, "impossibile creare il certificato TLS\n");
		return 1;
	}

	// Identita' del device: fingerprint = SHA-256 del certificato DER.
	DeviceInfo info;
	info.alias = alias;
	info.port = port;
	info.fingerprint = tls.fingerprint;
	info.protocol = "https";

	FileSink sink(destDir);
	std::string err;
	if (!sink.EnsureDir(&err)) {
		fprintf(stderr, "cartella di destinazione non utilizzabile: %s\n",
			err.c_str());
		return 1;
	}

	ReceiveSession session;
	SocketHttpServer server;
	gServer = &server;
	// Il server serve le connessioni in parallelo: sessione e anti-flood
	// sono protetti da recvMtx (mai preso durante l'arrivo dei byte).
	// promptMtx serializza le domande sul terminale.
	std::mutex recvMtx;
	std::mutex promptMtx;
	bool promptWaiting = false;
	time_t rateWindowStart = 0;
	int rateCount = 0;

	// 1) prepare-upload: verifica PIN, chiedi conferma, genera sessionId+token.
	server.Route("POST", kApiPrepareUpload,
		[&](const HttpRequest& req) {
		// Anti-flood: max 15 prepare-upload ogni 10s -> 429.
		{
			std::lock_guard<std::mutex> lock(recvMtx);
			time_t now = time(nullptr);
			if (now - rateWindowStart >= 10) {
				rateWindowStart = now;
				rateCount = 0;
			}
			if (++rateCount > 15)
				return HttpServerResponse::Empty(429);
		}
		// Verifica PIN se richiesto.
		if (!requiredPin.empty()) {
			std::string pin = req.Query("pin");
			if (pin != requiredPin) {
				fprintf(stderr, "PIN errato da %s (ricevuto: \"%s\")\n",
					req.headers.count("host")
						? req.headers.at("host").c_str() : "?",
					pin.c_str());
				return HttpServerResponse::Empty(401);
			}
		}

		IncomingPrepareUpload in;
		try {
			in = ParsePrepareUploadRequest(req.body);
		} catch (const std::exception& e) {
			fprintf(stderr, "prepare-upload non valido: %s\n", e.what());
			return HttpServerResponse::Empty(400);
		}

		// Messaggio di testo (testo nel preview): si stampa, niente da
		// trasferire; 204 come l'app ufficiale.
		std::string message;
		if (MessageOf(in.files, &message)) {
			std::lock_guard<std::mutex> lock(promptMtx);
			printf("\nMessaggio da \"%s\":\n%s\n", in.sender.alias.c_str(),
				message.c_str());
			return HttpServerResponse::Empty(204);
		}

		// Una sessione alla volta: 409 subito se c'e' un trasferimento in
		// corso o un'altra richiesta in attesa di risposta.
		{
			std::lock_guard<std::mutex> lock(recvMtx);
			if (session.IsActive() || promptWaiting)
				return HttpServerResponse::Empty(409);
			promptWaiting = true;
		}

		// Conferma interattiva (a meno di --auto).
		bool accepted = true;
		if (!autoAccept) {
			std::lock_guard<std::mutex> lock(promptMtx);
			accepted = AskConfirmation(in);
			if (!accepted)
				printf("Rifiutato.\n");
		} else {
			std::lock_guard<std::mutex> lock(promptMtx);
			printf("\nRichiesta da \"%s\" (%s): %zu file\n",
				in.sender.alias.c_str(), in.sender.deviceType.c_str(),
				in.files.size());
			for (const auto& f : in.files) {
				printf("  - %s (%lld byte, %s)\n", f.fileName.c_str(),
					f.size, f.fileType.c_str());
			}
		}

		std::lock_guard<std::mutex> lock(recvMtx);
		promptWaiting = false;
		if (!accepted)
			return HttpServerResponse::Empty(403);
		PrepareOutcome out = session.Prepare(in,
			ReceiveSession::AcceptPolicy(), req.clientHost);
		switch (out.status) {
			case PrepareStatus::SessionBusy:
				return HttpServerResponse::Empty(409);
			case PrepareStatus::NothingAccepted:
				return HttpServerResponse::Empty(204);
			case PrepareStatus::Accepted:
				break;
		}

		printf("Sessione %s avviata; in attesa degli upload...\n",
			out.result.sessionId.c_str());

		return HttpServerResponse::Json(200,
			BuildPrepareUploadResponse(out.result.sessionId,
				out.result.fileTokens).Dump());
	});

	// 2) upload: valida token, scrivi i byte su disco a blocchi, segna come
	// ricevuto. In streaming: il file non passa mai interamente dalla RAM.
	server.RouteStream("POST", kApiUpload,
		[&](const HttpRequest& req, const BodyReader& read) {
		std::string sessionId = req.Query("sessionId");
		std::string fileId = req.Query("fileId");
		std::string token = req.Query("token");

		// 400 parametri mancanti, 409 altra sessione in corso, 403 token/IP
		// non validi (tabella errori di /upload, protocollo v2.2).
		FileMetadata meta;
		DeviceInfo sender;
		{
			std::lock_guard<std::mutex> lock(recvMtx);
			int check = session.UploadStatus(sessionId, fileId, token,
				req.clientHost);
			if (check != 0)
				return HttpServerResponse::Empty(check);
			const FileMetadata* m = session.File(fileId);
			if (m == nullptr)
				return HttpServerResponse::Empty(403);
			meta = *m;
			sender = session.Sender();
			session.BeginUpload(fileId);
		}

		// sha256 errato -> 422 (protocollo v2.2), file scartato.
		UploadOutcome up = ReceiveUpload(sink, meta, sender,
			req.contentLength, read);

		std::lock_guard<std::mutex> lock(recvMtx);
		if (up.status != 200) {
			session.AbortUpload(sessionId, fileId);
			fprintf(stderr, "upload di %s non salvato: %s\n",
				meta.fileName.c_str(), up.error.c_str());
			return HttpServerResponse::Empty(up.status);
		}

		printf("  [RICEVUTO] %s -> %s (%lld byte)\n", meta.fileName.c_str(),
			up.path.c_str(), up.bytes);
		if (!session.MarkReceived(sessionId, fileId))
			return HttpServerResponse::Empty(200); // sessione annullata

		if (session.IsComplete()) {
			printf("Sessione completata: tutti i file ricevuti.\n");
			session.Reset();
		}
		return HttpServerResponse::Empty(200);
	});

	// 3) cancel: annulla la sessione in corso.
	server.Route("POST", kApiCancel, [&](const HttpRequest& req) {
		std::lock_guard<std::mutex> lock(recvMtx);
		if (session.Cancel(req.Query("sessionId")))
			printf("Sessione annullata dal mittente.\n");
		return HttpServerResponse::Empty(200);
	});

	// 4) register (L2): un dispositivo ci contatta via HTTP per registrarsi.
	server.Route("POST", kApiRegister, [&](const HttpRequest&) {
		return HttpServerResponse::Json(200, info.ToJson().Dump());
	});

	// 5) info: GET per ottenere il DeviceInfo (v1 e v2).
	auto infoHandler = [&](const HttpRequest&) {
		return HttpServerResponse::Json(200, info.ToJson().Dump());
	};
	server.Route("GET", kApiInfo, infoHandler);
	server.Route("GET", "/api/localsend/v1/info", infoHandler);

	server.EnableTls(tls.ctx);

	if (!server.Start(port)) {
		fprintf(stderr, "impossibile aprire la porta %d (occupata?)\n", port);
		return 1;
	}

	// Avvia l'annuncio multicast (L2).
	MulticastAnnouncer announcer(info);
	bool multicastOk = announcer.Start();

	printf("Ricevente: %s (fp %.8s...)\n", info.alias.c_str(),
		info.fingerprint.c_str());
	printf("In ascolto su 0.0.0.0:%d  ->  cartella %s\n", port,
		sink.Dir().c_str());
	if (!requiredPin.empty())
		printf("PIN richiesto: %s\n", requiredPin.c_str());
	if (autoAccept)
		printf("Accettazione automatica attiva\n");
	if (multicastOk)
		printf("Scoperta LAN attiva (multicast %s:%d)\n",
			kMulticastGroup, kDefaultPort);
	else
		fprintf(stderr, "avviso: multicast non disponibile; "
			"raggiungibile solo per IP\n");
	printf("Premi Ctrl-C per uscire.\n");

	server.Run();
	server.Stop(); // chiude le connessioni aperte e aspetta i loro thread

	announcer.Stop();
	FreeTlsIdentity(tls);
	printf("\nServer fermato.\n");
	return 0;
}
