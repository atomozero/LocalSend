// Genera un certificato self-signed e un contesto TLS server con OpenSSL 3.

#include "net/TlsContext.h"

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include <fcntl.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

namespace LocalSend {

namespace {

std::string
HexOf(const unsigned char* hash, unsigned int len)
{
	static const char* hex = "0123456789abcdef";
	std::string out;
	out.reserve(len * 2);
	for (unsigned int i = 0; i < len; i++) {
		out += hex[hash[i] >> 4];
		out += hex[hash[i] & 0x0f];
	}
	return out;
}


std::string
Sha256Hex(const unsigned char* data, int len)
{
	unsigned char hash[SHA256_DIGEST_LENGTH];
	SHA256(data, static_cast<size_t>(len), hash);
	return HexOf(hash, SHA256_DIGEST_LENGTH);
}


// Fingerprint (SHA-256 del DER) + SSL_CTX server da chiave e certificato.
// Non prende possesso di pkey/cert: SSL_CTX_use_* ne tiene un riferimento.
TlsIdentity
MakeIdentity(EVP_PKEY* pkey, X509* cert)
{
	TlsIdentity id{nullptr, ""};

	unsigned char* der = nullptr;
	int derLen = i2d_X509(cert, &der);
	if (derLen <= 0 || der == nullptr)
		return id;
	std::string fingerprint = Sha256Hex(der, derLen);
	OPENSSL_free(der);

	SSL_CTX* ctx = SSL_CTX_new(TLS_server_method());
	if (!ctx) {
		fprintf(stderr, "TLS: creazione SSL_CTX fallita\n");
		return id;
	}
	if (SSL_CTX_use_certificate(ctx, cert) != 1
			|| SSL_CTX_use_PrivateKey(ctx, pkey) != 1
			|| SSL_CTX_check_private_key(ctx) != 1) {
		fprintf(stderr, "TLS: chiave e certificato non coerenti\n");
		SSL_CTX_free(ctx);
		return id;
	}
	id.ctx = ctx;
	id.fingerprint = fingerprint;
	return id;
}


// Genera chiave RSA-2048 e certificato self-signed. false su errore.
bool
GenerateKeyAndCert(const std::string& commonName, EVP_PKEY** outKey,
	X509** outCert)
{
	EVP_PKEY* pkey = EVP_RSA_gen(2048);
	if (!pkey) {
		fprintf(stderr, "TLS: generazione chiave RSA fallita\n");
		return false;
	}

	X509* cert = X509_new();
	if (!cert) {
		EVP_PKEY_free(pkey);
		return false;
	}

	ASN1_INTEGER_set(X509_get_serialNumber(cert), 1);
	X509_gmtime_adj(X509_get_notBefore(cert), 0);
	X509_gmtime_adj(X509_get_notAfter(cert), 365L * 24 * 3600 * 10);
	X509_set_pubkey(cert, pkey);

	X509_NAME* name = X509_get_subject_name(cert);
	X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
		(const unsigned char*)commonName.c_str(), -1, -1, 0);
	X509_set_issuer_name(cert, name);

	if (!X509_sign(cert, pkey, EVP_sha256())) {
		fprintf(stderr, "TLS: firma del certificato fallita\n");
		X509_free(cert);
		EVP_PKEY_free(pkey);
		return false;
	}
	*outKey = pkey;
	*outCert = cert;
	return true;
}


// Scrive un PEM in modo atomico: file temporaneo con i permessi dati, poi
// rename. Un crash a meta' non lascia mai un PEM troncato al suo posto.
bool
WritePem(const std::string& path, mode_t mode, EVP_PKEY* pkey, X509* cert)
{
	std::string tmp = path + ".tmp";
	int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
	if (fd < 0)
		return false;
	FILE* f = fdopen(fd, "w");
	if (!f) {
		close(fd);
		unlink(tmp.c_str());
		return false;
	}
	bool ok = pkey != nullptr
		? PEM_write_PrivateKey(f, pkey, nullptr, nullptr, 0, nullptr,
			nullptr) == 1
		: PEM_write_X509(f, cert) == 1;
	if (fclose(f) != 0)
		ok = false;
	if (!ok || rename(tmp.c_str(), path.c_str()) != 0) {
		unlink(tmp.c_str());
		return false;
	}
	return true;
}

} // namespace


std::string
Sha256Hex(const std::string& data)
{
	return Sha256Hex(reinterpret_cast<const unsigned char*>(data.data()),
		static_cast<int>(data.size()));
}


TlsIdentity
CreateSelfSignedTls(const std::string& commonName)
{
	EVP_PKEY* pkey = nullptr;
	X509* cert = nullptr;
	if (!GenerateKeyAndCert(commonName, &pkey, &cert))
		return TlsIdentity{nullptr, ""};
	TlsIdentity id = MakeIdentity(pkey, cert);
	X509_free(cert);
	EVP_PKEY_free(pkey);
	return id;
}


TlsIdentity
LoadOrCreateTls(const std::string& keyPath, const std::string& certPath,
	const std::string& commonName)
{
	if (keyPath.empty() || certPath.empty())
		return CreateSelfSignedTls(commonName);

	// 1) Identita' gia' salvata.
	EVP_PKEY* pkey = nullptr;
	X509* cert = nullptr;
	if (FILE* kf = fopen(keyPath.c_str(), "r")) {
		pkey = PEM_read_PrivateKey(kf, nullptr, nullptr, nullptr);
		fclose(kf);
	}
	if (FILE* cf = fopen(certPath.c_str(), "r")) {
		cert = PEM_read_X509(cf, nullptr, nullptr, nullptr);
		fclose(cf);
	}
	if (pkey != nullptr && cert != nullptr) {
		TlsIdentity id = MakeIdentity(pkey, cert);
		X509_free(cert);
		EVP_PKEY_free(pkey);
		if (id.ctx != nullptr)
			return id;
		fprintf(stderr, "TLS: identita' salvata non valida, la rigenero\n");
	} else {
		X509_free(cert);
		EVP_PKEY_free(pkey);
	}

	// 2) Nuova identita', salvata per i prossimi avvii.
	pkey = nullptr;
	cert = nullptr;
	if (!GenerateKeyAndCert(commonName, &pkey, &cert))
		return TlsIdentity{nullptr, ""};
	if (!WritePem(keyPath, 0600, pkey, nullptr)
			|| !WritePem(certPath, 0644, nullptr, cert)) {
		fprintf(stderr, "TLS: impossibile salvare l'identita' in %s: il "
			"fingerprint cambiera' al prossimo avvio\n", keyPath.c_str());
	}
	TlsIdentity id = MakeIdentity(pkey, cert);
	X509_free(cert);
	EVP_PKEY_free(pkey);
	return id;
}


Sha256Stream::Sha256Stream()
	:
	fCtx(EVP_MD_CTX_new())
{
	if (fCtx != nullptr)
		EVP_DigestInit_ex(static_cast<EVP_MD_CTX*>(fCtx), EVP_sha256(),
			nullptr);
}


Sha256Stream::~Sha256Stream()
{
	EVP_MD_CTX_free(static_cast<EVP_MD_CTX*>(fCtx));
}


void
Sha256Stream::Update(const char* data, size_t len)
{
	if (fCtx != nullptr && len > 0)
		EVP_DigestUpdate(static_cast<EVP_MD_CTX*>(fCtx), data, len);
}


std::string
Sha256Stream::HexDigest()
{
	if (fCtx == nullptr)
		return std::string();
	unsigned char hash[EVP_MAX_MD_SIZE];
	unsigned int len = 0;
	if (EVP_DigestFinal_ex(static_cast<EVP_MD_CTX*>(fCtx), hash, &len) != 1)
		return std::string();
	return HexOf(hash, len);
}


void
FreeTlsIdentity(TlsIdentity& identity)
{
	if (identity.ctx) {
		SSL_CTX_free(static_cast<SSL_CTX*>(identity.ctx));
		identity.ctx = nullptr;
	}
}

} // namespace LocalSend
