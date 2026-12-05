#include "server/FileSink.h"

#include <sys/stat.h>
#include <unistd.h>

#include <File.h>
#include <FindDirectory.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <String.h>
#include <TypeConstants.h>
#include <fs_index.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>
#include <utility>

namespace LocalSend {

namespace {

// Rende assoluta la cartella di destinazione. Un percorso relativo viene
// risolto contro la HOME dell'utente, NON contro la cartella di lavoro: al
// boot o lanciando dalla Deskbar la CWD e' imprevedibile (/, /boot/home, ...)
// e i file finivano dove nessuno li cercava. Cosi' "./ricevuti" diventa
// sempre "<home>/ricevuti".
std::string
NormalizeDir(std::string dir)
{
	while (dir.size() > 1 && dir.back() == '/')
		dir.pop_back();
	if (dir.empty())
		dir = "Downloads";
	if (dir[0] == '/')
		return dir; // gia' assoluto
	if (dir.rfind("./", 0) == 0)
		dir = dir.substr(2);
	BPath home;
	if (find_directory(B_USER_DIRECTORY, &home) == B_OK && home.Path() != NULL)
		return std::string(home.Path()) + "/" + dir;
	return dir; // fallback: lascia com'e'
}


// Crea (una volta per volume) l'indice di "LocalSend:sender", cosi' le
// query di Tracker sul mittente funzionano. Se esiste gia' o il file
// system non supporta indici, l'errore e' ignorato: l'attributo viene
// scritto comunque.
void
EnsureSenderIndex(const std::string& path)
{
	static std::set<dev_t> sDone;
	static std::mutex sMtx;
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return;
	std::lock_guard<std::mutex> lock(sMtx);
	if (!sDone.insert(st.st_dev).second)
		return;
	fs_create_index(st.st_dev, kAttrSender, B_STRING_TYPE, 0);
}

} // namespace

FileSink::FileSink(std::string destDir)
	:
	fDestDir(NormalizeDir(std::move(destDir)))
{
}


std::string
FileSink::Sanitize(const std::string& fileName)
{
	// Tieni solo cio' che segue l'ultimo separatore: scarta ogni componente di
	// path. Gestisci sia '/' sia '\\' per nomi provenienti da altri OS.
	size_t slash = fileName.find_last_of("/\\");
	std::string base = (slash == std::string::npos)
		? fileName : fileName.substr(slash + 1);
	// Scarta i caratteri di controllo e i NUL.
	std::string clean;
	clean.reserve(base.size());
	for (unsigned char c : base) {
		if (c >= 0x20 && c != 0x7f)
			clean += static_cast<char>(c);
	}
	if (clean.empty() || clean == "." || clean == "..")
		clean = "file";
	return clean;
}


bool
FileSink::EnsureDir(std::string* err) const
{
	std::string dir = Dir();
	struct stat st;
	if (stat(dir.c_str(), &st) == 0) {
		if (S_ISDIR(st.st_mode))
			return true;
		if (err)
			*err = dir + " esiste ma non e' una cartella";
		return false;
	}
	if (mkdir(dir.c_str(), 0755) == 0 || errno == EEXIST)
		return true;
	if (err)
		*err = std::string("mkdir ") + dir + ": " + std::strerror(errno);
	return false;
}


std::string
FileSink::UniquePath(const std::string& dir, const std::string& name)
{
	std::string base = dir + "/" + name;
	if (access(base.c_str(), F_OK) != 0)
		return base;

	// Inserisci un suffisso prima dell'estensione: "foto.png" -> "foto-1.png".
	size_t dot = name.find_last_of('.');
	std::string stem = (dot == std::string::npos) ? name : name.substr(0, dot);
	std::string ext = (dot == std::string::npos) ? "" : name.substr(dot);

	for (int n = 1; n < 10000; ++n) {
		std::string cand
			= dir + "/" + stem + "-" + std::to_string(n) + ext;
		if (access(cand.c_str(), F_OK) != 0)
			return cand;
	}
	return base; // resa: caso estremo, sovrascrivi
}


bool
FileSink::Open(const std::string& fileName, IncomingFile* in,
	std::string* err) const
{
	if (!EnsureDir(err))
		return false;

	std::lock_guard<std::mutex> lock(fMtx);
	in->dir = fDestDir;
	in->name = Sanitize(fileName);
	// Il .part ha un nome libero suo: due file omonimi in ricezione nella
	// stessa sessione non si pestano i piedi.
	in->partPath = UniquePath(in->dir, in->name + ".part");
	in->written = 0;
	in->file = fopen(in->partPath.c_str(), "wb");
	if (in->file == nullptr) {
		if (err)
			*err = std::string("apertura ") + in->partPath + ": "
				+ std::strerror(errno);
		return false;
	}
	return true;
}


bool
FileSink::Write(IncomingFile* in, const char* data, size_t len) const
{
	if (in->file == nullptr)
		return false;
	if (len > 0 && fwrite(data, 1, len, in->file) != len)
		return false;
	in->written += static_cast<long long>(len);
	return true;
}


void
FileSink::Abort(IncomingFile* in) const
{
	if (in->file != nullptr) {
		fclose(in->file);
		in->file = nullptr;
	}
	if (!in->partPath.empty())
		remove(in->partPath.c_str());
}


bool
FileSink::Commit(IncomingFile* in, const ReceivedFileInfo& info,
	std::string* outPath, std::string* err) const
{
	if (in->file == nullptr)
		return false;
	bool ok = fclose(in->file) == 0;
	in->file = nullptr;
	if (!ok) {
		remove(in->partPath.c_str());
		if (err)
			*err = std::string("scrittura ") + in->partPath + " fallita";
		return false;
	}

	std::string finalPath;
	{
		std::lock_guard<std::mutex> lock(fMtx);
		finalPath = UniquePath(in->dir, in->name);
		if (rename(in->partPath.c_str(), finalPath.c_str()) != 0) {
			remove(in->partPath.c_str());
			if (err)
				*err = std::string("rename ") + in->partPath + ": "
					+ std::strerror(errno);
			return false;
		}
	}

	ApplyReceivedInfo(finalPath, info);

	if (outPath)
		*outPath = finalPath;
	return true;
}


std::string
FileSink::Dir() const
{
	std::lock_guard<std::mutex> lock(fMtx);
	return fDestDir;
}


void
ApplyReceivedInfo(const std::string& path, const ReceivedFileInfo& info)
{
	BNode node(path.c_str());
	if (node.InitCheck() != B_OK)
		return;
	// Tipo MIME: Tracker mostra l'icona giusta e apre l'app giusta.
	if (!info.mimeType.empty()) {
		BNodeInfo nodeInfo(&node);
		nodeInfo.SetType(info.mimeType.c_str());
	}
	if (!info.senderAlias.empty()) {
		EnsureSenderIndex(path);
		BString alias(info.senderAlias.c_str());
		node.WriteAttrString(kAttrSender, &alias);
	}
	if (!info.senderFingerprint.empty()) {
		BString fp(info.senderFingerprint.c_str());
		node.WriteAttrString(kAttrFingerprint, &fp);
	}
	time_t now = time(nullptr);
	node.WriteAttr(kAttrReceived, B_TIME_TYPE, 0, &now, sizeof(now));
	// Data di modifica originale (metadata.modified del protocollo).
	// Per ultima, cosi' nessuna scrittura successiva la sovrascrive.
	if (info.modified > 0)
		node.SetModificationTime(info.modified);
}


void
FileSink::SetDir(const std::string& dir)
{
	std::string normalized = NormalizeDir(dir);
	std::lock_guard<std::mutex> lock(fMtx);
	fDestDir = normalized;
}

} // namespace LocalSend
