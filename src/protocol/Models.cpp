#include "protocol/Models.h"

#include <cstdio>

namespace LocalSend {

JsonValue
DeviceInfo::ToJson() const
{
	JsonValue v = JsonValue::Object();
	v["alias"] = alias;
	v["version"] = version;
	v["deviceModel"] = deviceModel;
	v["deviceType"] = deviceType;
	v["fingerprint"] = fingerprint;
	v["port"] = port;
	v["protocol"] = protocol;
	v["download"] = download;
	v["app"] = app; // marcatore Haiku (kAppId), campo ignorato dagli altri
	// Estensione Haiku (bacheca): solo se presente, per non toccare i
	// payload standard quando la bacheca non e' mai stata usata.
	if (boardRev > 0)
		v["boardRev"] = boardRev;
	return v;
}


DeviceInfo
DeviceInfo::FromJson(const JsonValue& v)
{
	DeviceInfo d;
	if (v.Has("alias"))
		d.alias = v.At("alias").AsString(d.alias);
	if (v.Has("version"))
		d.version = v.At("version").AsString(d.version);
	if (v.Has("deviceModel"))
		d.deviceModel = v.At("deviceModel").AsString(d.deviceModel);
	if (v.Has("deviceType"))
		d.deviceType = v.At("deviceType").AsString(d.deviceType);
	if (v.Has("fingerprint"))
		d.fingerprint = v.At("fingerprint").AsString();
	if (v.Has("port"))
		d.port = static_cast<int>(v.At("port").AsInt(d.port));
	if (v.Has("protocol"))
		d.protocol = v.At("protocol").AsString(d.protocol);
	if (v.Has("download"))
		d.download = v.At("download").AsBool(d.download);
	if (v.Has("boardRev"))
		d.boardRev = static_cast<int>(v.At("boardRev").AsInt(0));
	// Vuoto se assente: il default kAppId vale solo per l'info in USCITA,
	// non deve fingere che un peer qualsiasi sia la nostra app.
	d.app = v.Has("app") ? v.At("app").AsString() : std::string();
	return d;
}


JsonValue
FileMetadata::ToJson() const
{
	JsonValue v = JsonValue::Object();
	v["id"] = id;
	v["fileName"] = fileName;
	v["size"] = size;
	v["fileType"] = fileType;
	v["sha256"] = sha256.empty() ? JsonValue(nullptr) : JsonValue(sha256);
	v["preview"] = preview.empty() ? JsonValue(nullptr) : JsonValue(preview);

	if (!modified.empty() || !accessed.empty()) {
		JsonValue meta = JsonValue::Object();
		if (!modified.empty())
			meta["modified"] = modified;
		if (!accessed.empty())
			meta["accessed"] = accessed;
		v["metadata"] = meta;
	}
	return v;
}


FileMetadata
FileMetadata::FromJson(const JsonValue& v)
{
	FileMetadata f;
	if (v.Has("id"))
		f.id = v.At("id").AsString();
	if (v.Has("fileName"))
		f.fileName = v.At("fileName").AsString();
	if (v.Has("size"))
		f.size = v.At("size").AsInt();
	if (v.Has("fileType"))
		f.fileType = v.At("fileType").AsString(f.fileType);
	if (v.Has("sha256") && v.At("sha256").IsString())
		f.sha256 = v.At("sha256").AsString();
	if (v.Has("preview") && v.At("preview").IsString())
		f.preview = v.At("preview").AsString();
	if (v.Has("metadata")) {
		const JsonValue& m = v.At("metadata");
		if (m.Has("modified"))
			f.modified = m.At("modified").AsString();
		if (m.Has("accessed"))
			f.accessed = m.At("accessed").AsString();
	}
	return f;
}


namespace {

// Giorni dal 1970-01-01 per una data del calendario gregoriano
// (algoritmo "days from civil" di Howard Hinnant).
long long
DaysFromCivil(long long y, unsigned m, unsigned d)
{
	y -= m <= 2;
	const long long era = (y >= 0 ? y : y - 399) / 400;
	const unsigned yoe = static_cast<unsigned>(y - era * 400);
	const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + static_cast<long long>(doe) - 719468;
}

} // namespace


bool
MessageOf(const std::vector<FileMetadata>& files, std::string* text)
{
	if (files.size() != 1)
		return false;
	const FileMetadata& f = files.front();
	if (f.fileType != "text" && f.fileType.rfind("text/", 0) != 0)
		return false;
	if (f.size > kMaxMessageBytes || f.preview.empty()
			|| static_cast<long long>(f.preview.size()) > kMaxMessageBytes)
		return false;
	if (text != nullptr)
		*text = f.preview;
	return true;
}


bool
ParseIso8601(const std::string& text, long long* outEpoch)
{
	int year, month, day, hour, minute, second;
	int consumed = 0;
	if (sscanf(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d%n", &year, &month,
			&day, &hour, &minute, &second, &consumed) != 6)
		return false;
	if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23
			|| minute > 59 || second > 60)
		return false;

	const char* p = text.c_str() + consumed;
	// Frazioni di secondo: ignorate.
	if (*p == '.') {
		p++;
		while (*p >= '0' && *p <= '9')
			p++;
	}
	long long offset = 0;
	if (*p == '+' || *p == '-') {
		int oh = 0;
		int om = 0;
		if (sscanf(p + 1, "%2d:%2d", &oh, &om) != 2
				&& sscanf(p + 1, "%2d%2d", &oh, &om) != 2)
			return false;
		offset = (oh * 3600LL + om * 60LL) * (*p == '-' ? -1 : 1);
	} else if (*p != 'Z' && *p != 'z' && *p != '\0') {
		return false;
	}

	*outEpoch = DaysFromCivil(year, static_cast<unsigned>(month),
			static_cast<unsigned>(day)) * 86400LL
		+ hour * 3600LL + minute * 60LL + second - offset;
	return true;
}


JsonValue
BuildPrepareUpload(const DeviceInfo& info,
	const std::vector<FileMetadata>& files)
{
	JsonValue root = JsonValue::Object();
	root["info"] = info.ToJson();

	JsonValue filesObj = JsonValue::Object();
	for (const auto& f : files)
		filesObj[f.id] = f.ToJson();
	root["files"] = filesObj;
	return root;
}


PrepareUploadResult
ParsePrepareUploadResponse(const std::string& body)
{
	PrepareUploadResult r;
	JsonValue v = JsonValue::Parse(body);
	if (v.Has("sessionId"))
		r.sessionId = v.At("sessionId").AsString();
	if (v.Has("files")) {
		const JsonValue& files = v.At("files");
		for (const auto& kv : files.Items())
			r.fileTokens[kv.first] = kv.second.AsString();
	}
	return r;
}


IncomingPrepareUpload
ParsePrepareUploadRequest(const std::string& body)
{
	IncomingPrepareUpload req;
	JsonValue v = JsonValue::Parse(body);
	if (v.Has("info"))
		req.sender = DeviceInfo::FromJson(v.At("info"));
	if (v.Has("files")) {
		const JsonValue& files = v.At("files");
		for (const auto& kv : files.Items()) {
			FileMetadata f = FileMetadata::FromJson(kv.second);
			// La chiave dell'oggetto e' la fonte autorevole del fileId: usala
			// anche se "id" interno manca o diverge.
			if (f.id.empty())
				f.id = kv.first;
			req.files.push_back(f);
		}
	}
	return req;
}


JsonValue
BuildPrepareUploadResponse(const std::string& sessionId,
	const std::map<std::string, std::string>& fileTokens)
{
	JsonValue root = JsonValue::Object();
	root["sessionId"] = sessionId;
	JsonValue files = JsonValue::Object();
	for (const auto& kv : fileTokens)
		files[kv.first] = kv.second;
	root["files"] = files;
	return root;
}

} // namespace LocalSend
