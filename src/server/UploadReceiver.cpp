#include "server/UploadReceiver.h"

#include "net/TlsContext.h"
#include "server/ReceiveSession.h"

namespace LocalSend {

UploadOutcome
ReceiveUpload(const FileSink& sink, const FileMetadata& meta,
	const DeviceInfo& sender, long long contentLength,
	const BodyReader& read)
{
	UploadOutcome out;

	IncomingFile in;
	if (!sink.Open(meta.fileName, &in, &out.error)) {
		out.status = 500;
		return out;
	}

	bool verify = !meta.sha256.empty();
	Sha256Stream hash;
	char buf[65536];
	while (true) {
		long long n = read(buf, sizeof(buf));
		if (n == 0)
			break;
		if (n < 0) {
			sink.Abort(&in);
			out.status = 400;
			out.error = "connessione interrotta durante l'upload";
			return out;
		}
		if (!sink.Write(&in, buf, static_cast<size_t>(n))) {
			sink.Abort(&in);
			out.status = 500;
			out.error = "scrittura su disco fallita";
			return out;
		}
		if (verify)
			hash.Update(buf, static_cast<size_t>(n));
	}
	out.bytes = in.written;

	if (out.bytes != contentLength) {
		sink.Abort(&in);
		out.status = 400;
		out.error = "body incompleto";
		return out;
	}
	// Integrita': file corrotto scartato, mai rinominato al nome finale
	// (protocollo v2.2: 422).
	if (verify && !Sha256Equal(meta.sha256, hash.HexDigest())) {
		sink.Abort(&in);
		out.status = 422;
		out.error = "sha256 non corrisponde";
		return out;
	}

	ReceivedFileInfo info;
	info.mimeType = meta.fileType;
	long long modified = 0;
	if (!meta.modified.empty() && ParseIso8601(meta.modified, &modified))
		info.modified = static_cast<time_t>(modified);
	info.senderAlias = sender.alias;
	info.senderFingerprint = sender.fingerprint;

	if (!sink.Commit(&in, info, &out.path, &out.error)) {
		out.status = 500;
		return out;
	}
	out.status = 200;
	return out;
}

} // namespace LocalSend
