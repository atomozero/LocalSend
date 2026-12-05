// Orchestrazione del ricevente (L1): genera sessionId + token, valida gli
// upload in arrivo, traccia il completamento. Speculare a UploadSession
// (mittente, L0): stessa nozione di sessionId+token, lato opposto. NON dipende
// dai socket ne' da IHttpServer: logica pura, testabile senza rete.
// Non e' thread-safe: con il server a connessioni parallele il chiamante
// la protegge con un mutex (ma non durante la ricezione dei byte).
#ifndef _LOCALSEND_RECEIVE_SESSION_H
#define _LOCALSEND_RECEIVE_SESSION_H

#include <functional>
#include <map>
#include <string>

#include "protocol/Models.h"

namespace LocalSend {

// Esito di un prepare-upload ricevuto, mappabile 1:1 su un codice HTTP:
//   Accepted        -> 200 + body (sessionId + token)
//   NothingAccepted -> 204 (nessun file accettato)
//   SessionBusy     -> 409 (un'altra sessione e' gia' in corso)
enum class PrepareStatus { Accepted, NothingAccepted, SessionBusy };

struct PrepareOutcome {
	PrepareStatus status = PrepareStatus::NothingAccepted;
	PrepareUploadResult result; // valido solo se status == Accepted
};

class ReceiveSession {
public:
	// Genera i token (sessionId e token per file). Default: stringa casuale.
	// Iniettabile per test deterministici.
	typedef std::function<std::string()> TokenGen;
	// Decide se accettare un file. Default (nullptr): accetta tutto.
	typedef std::function<bool(const FileMetadata&)> AcceptPolicy;

	explicit ReceiveSession(TokenGen gen = nullptr);

	// Gestisce un prepare-upload in arrivo: sceglie i file accettati e assegna
	// i token. Crea una nuova sessione solo se almeno un file e' accettato.
	// 'senderHost' e' l'IP del mittente (dal socket): la sessione vi resta
	// legata, cosi' l'upload puo' essere rifiutato se arriva da un IP diverso
	// (requisito del protocollo). Vuoto = nessun binding (test/legacy).
	PrepareOutcome Prepare(const IncomingPrepareUpload& req,
		const AcceptPolicy& accept = nullptr,
		const std::string& senderHost = "");

	// Valida una richiesta di upload (sessionId + fileId + token coerenti con
	// la sessione attiva e file non gia' ricevuto ne' in ricezione). Se la sessione e' legata a
	// un IP e 'senderHost' e' noto e diverso, l'upload viene rifiutato.
	bool ValidateUpload(const std::string& sessionId, const std::string& fileId,
		const std::string& token, const std::string& senderHost = "") const;

	// Esito di una richiesta di upload come codice HTTP (protocollo v2.2):
	//   0   = valida, procedi a ricevere i byte
	//   400 = parametri obbligatori mancanti
	//   409 = c'e' un'altra sessione in corso (sessionId diverso)
	//   403 = token/fileId non validi, file gia' ricevuto o IP diverso
	int UploadStatus(const std::string& sessionId, const std::string& fileId,
		const std::string& token, const std::string& senderHost = "") const;

	// Il file comincia ad arrivare: finche' non arriva o fallisce, un
	// secondo upload dello stesso file e' rifiutato (403). Ritorna false
	// se sconosciuto.
	bool BeginUpload(const std::string& fileId);

	// Upload fallito: il file torna ricevibile (il mittente puo' ritentare).
	// Senza effetto se 'sessionId' non e' piu' la sessione attiva.
	void AbortUpload(const std::string& sessionId, const std::string& fileId);

	// Segna un file come ricevuto per intero. Ritorna false se sconosciuto
	// o se 'sessionId' non e' piu' la sessione attiva (annullata durante
	// l'upload, magari sostituita da una nuova che riusa gli stessi fileId).
	bool MarkReceived(const std::string& sessionId, const std::string& fileId);

	// Tutti i file accettati sono stati ricevuti.
	bool IsComplete() const;

	// C'e' una sessione in corso (creata e non ancora annullata/azzerata).
	bool IsActive() const { return fActive; }

	// Annulla la sessione se l'id combacia (gestione di /cancel). Ritorna true
	// se qualcosa e' stato annullato.
	bool Cancel(const std::string& sessionId);

	// Azzera lo stato per accettare una nuova sessione (dopo il completamento).
	void Reset();

	const std::string& SessionId() const { return fSessionId; }

	// Chi ha aperto la sessione corrente (blocco "info" del prepare-upload).
	const DeviceInfo& Sender() const { return fSender; }

	// Metadati del file accettato (nome, size, tipo), o nullptr se assente.
	const FileMetadata* File(const std::string& fileId) const;

private:
	struct Entry {
		FileMetadata meta;
		std::string token;
		bool received = false;
		bool inProgress = false;
	};

	TokenGen fGenerator;
	bool fActive = false;
	std::string fSessionId;
	std::string fSenderHost; // IP del mittente legato alla sessione (vuoto = no)
	DeviceInfo fSender;
	std::map<std::string, Entry> fEntries; // fileId -> stato
};

// Confronta lo sha256 dichiarato dal mittente nel prepare-upload con quello
// calcolato sui byte ricevuti (hex minuscolo, come Sha256Hex). Il dichiarato
// e' confrontato case-insensitive. Su false il ricevente risponde 422
// (protocollo v2.2). Logica pura: l'hash lo calcola il chiamante.
bool Sha256Equal(const std::string& declared, const std::string& actualHex);

} // namespace LocalSend

#endif // _LOCALSEND_RECEIVE_SESSION_H
