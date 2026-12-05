#include "server/ReceiveSession.h"

#include <utility>

#include "protocol/Fingerprint.h"

namespace LocalSend {

ReceiveSession::ReceiveSession(TokenGen gen)
	:
	fGenerator(gen ? std::move(gen) : TokenGen(&GenerateFingerprint))
{
}


PrepareOutcome
ReceiveSession::Prepare(const IncomingPrepareUpload& req,
	const AcceptPolicy& accept, const std::string& senderHost)
{
	if (fActive)
		return PrepareOutcome{PrepareStatus::SessionBusy, {}};

	std::map<std::string, Entry> entries;
	PrepareUploadResult result;
	for (const auto& f : req.files) {
		if (accept && !accept(f))
			continue; // file rifiutato: niente token
		std::string token = fGenerator();
		result.fileTokens[f.id] = token;
		entries[f.id] = Entry{f, token, false, false};
	}

	if (entries.empty())
		return PrepareOutcome{PrepareStatus::NothingAccepted, {}};

	// Almeno un file accettato: apri la sessione.
	fSessionId = fGenerator();
	result.sessionId = fSessionId;
	fEntries = std::move(entries);
	fSenderHost = senderHost;
	fSender = req.sender;
	fActive = true;
	return PrepareOutcome{PrepareStatus::Accepted, result};
}


bool
ReceiveSession::ValidateUpload(const std::string& sessionId,
	const std::string& fileId, const std::string& token,
	const std::string& senderHost) const
{
	if (!fActive || sessionId != fSessionId)
		return false;
	// Binding all'IP: se la sessione e' legata a un host e l'upload arriva da
	// un IP noto e diverso, rifiuta (token intercettato da un altro IP).
	if (!fSenderHost.empty() && !senderHost.empty()
			&& senderHost != fSenderHost)
		return false;
	auto it = fEntries.find(fileId);
	if (it == fEntries.end())
		return false;
	if (it->second.received || it->second.inProgress)
		return false; // gia' ricevuto o in arrivo: niente doppioni
	return token == it->second.token;
}


int
ReceiveSession::UploadStatus(const std::string& sessionId,
	const std::string& fileId, const std::string& token,
	const std::string& senderHost) const
{
	if (sessionId.empty() || fileId.empty() || token.empty())
		return 400;
	if (fActive && sessionId != fSessionId)
		return 409;
	return ValidateUpload(sessionId, fileId, token, senderHost) ? 0 : 403;
}


bool
ReceiveSession::BeginUpload(const std::string& fileId)
{
	auto it = fEntries.find(fileId);
	if (it == fEntries.end())
		return false;
	it->second.inProgress = true;
	return true;
}


void
ReceiveSession::AbortUpload(const std::string& sessionId,
	const std::string& fileId)
{
	if (!IsActive() || sessionId != fSessionId)
		return;
	auto it = fEntries.find(fileId);
	if (it != fEntries.end())
		it->second.inProgress = false;
}


bool
ReceiveSession::MarkReceived(const std::string& sessionId,
	const std::string& fileId)
{
	if (!IsActive() || sessionId != fSessionId)
		return false;
	auto it = fEntries.find(fileId);
	if (it == fEntries.end())
		return false;
	it->second.inProgress = false;
	it->second.received = true;
	return true;
}


bool
ReceiveSession::IsComplete() const
{
	if (!fActive || fEntries.empty())
		return false;
	for (const auto& kv : fEntries) {
		if (!kv.second.received)
			return false;
	}
	return true;
}


bool
ReceiveSession::Cancel(const std::string& sessionId)
{
	if (!fActive || sessionId != fSessionId)
		return false;
	Reset();
	return true;
}


void
ReceiveSession::Reset()
{
	fActive = false;
	fSessionId.clear();
	fSenderHost.clear();
	fSender = DeviceInfo();
	fEntries.clear();
}


const FileMetadata*
ReceiveSession::File(const std::string& fileId) const
{
	auto it = fEntries.find(fileId);
	return it == fEntries.end() ? nullptr : &it->second.meta;
}


bool
Sha256Equal(const std::string& declared, const std::string& actualHex)
{
	if (declared.size() != actualHex.size())
		return false;
	for (size_t i = 0; i < declared.size(); ++i) {
		char c = declared[i];
		if (c >= 'A' && c <= 'Z')
			c += 32;
		if (c != actualHex[i])
			return false;
	}
	return true;
}

} // namespace LocalSend
