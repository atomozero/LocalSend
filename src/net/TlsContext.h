// Genera un certificato self-signed e crea un contesto TLS server (SSL_CTX).
// Usato per rendere il server HTTPS come richiesto dal protocollo LocalSend.
#ifndef _LOCALSEND_TLS_CONTEXT_H
#define _LOCALSEND_TLS_CONTEXT_H

#include <cstddef>
#include <string>

namespace LocalSend {

// Identita' TLS: contesto OpenSSL + fingerprint SHA-256 del certificato.
// Il fingerprint e' l'hash esadecimale del certificato in formato DER,
// come definito dal protocollo LocalSend v2.2.
struct TlsIdentity {
	void* ctx;                  // SSL_CTX* (void* per evitare include OpenSSL)
	std::string fingerprint;    // SHA-256 hex del certificato DER
};

// Crea un certificato self-signed RSA-2048, un SSL_CTX server configurato,
// e calcola il fingerprint. Ritorna ctx=nullptr se qualcosa fallisce.
// Identita' effimera: a ogni chiamata nasce un fingerprint diverso.
TlsIdentity CreateSelfSignedTls(const std::string& commonName);

// Identita' persistente: carica chiave e certificato da keyPath/certPath
// (PEM) se ci sono e sono coerenti; altrimenti li genera e li salva (la
// chiave con permessi 0600). Cosi' il fingerprint, cioe' l'identita' del
// dispositivo per preferiti e contatti prioritari degli altri peer, resta
// lo stesso tra un avvio e l'altro. Se il salvataggio fallisce l'identita'
// generata vale comunque per questa sessione.
TlsIdentity LoadOrCreateTls(const std::string& keyPath,
	const std::string& certPath, const std::string& commonName);

// Libera il contesto SSL.
void FreeTlsIdentity(TlsIdentity& identity);

// SHA-256 di un buffer, come stringa esadecimale minuscola. Usato per il
// fingerprint del certificato e per verificare l'integrita' dei file ricevuti
// contro il campo "sha256" dei metadati (protocollo LocalSend v2.2).
std::string Sha256Hex(const std::string& data);

// SHA-256 incrementale, per verificare un file mentre arriva a blocchi
// senza tenerlo tutto in memoria.
class Sha256Stream {
public:
	Sha256Stream();
	~Sha256Stream();

	void Update(const char* data, size_t len);
	// Hex minuscolo, come Sha256Hex. Da chiamare una sola volta.
	std::string HexDigest();

private:
	Sha256Stream(const Sha256Stream&) = delete;
	Sha256Stream& operator=(const Sha256Stream&) = delete;

	void* fCtx; // EVP_MD_CTX*
};

} // namespace LocalSend

#endif // _LOCALSEND_TLS_CONTEXT_H
