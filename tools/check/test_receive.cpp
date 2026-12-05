// Test host-side del lato RICEVENTE (L1-prep). A differenza degli altri file in
// tools/check (che vanno provati su Haiku reale per il comportamento di rete),
// questo e' logica di protocollo pura: compila e gira su qualunque host.
//
// Compila dalla radice del repo con "make test-receive" (vedi Makefile), che
// raccoglie i sorgenti di protocollo + server e lancia l'eseguibile.

#include <cstdio>
#include <memory>
#include <string>

#include "net/IHttpServer.h"
#include "protocol/Models.h"
#include "server/ReceiveSession.h"

static int gFailures = 0;

#define CHECK(cond)                                                       \
	do {                                                                  \
		if (!(cond)) {                                                    \
			std::printf("  FAIL: %s (riga %d)\n", #cond, __LINE__);       \
			++gFailures;                                                  \
		}                                                                 \
	} while (0)

using namespace LocalSend;

// Costruisce un body prepare-upload realistico usando il lato MITTENTE, cosi'
// il test verifica anche la simmetria send <-> receive.
static std::string
MakeRequestBody()
{
	DeviceInfo info;
	info.alias = "iPhone di Andrea";
	info.fingerprint = "abc123";
	info.deviceType = "mobile";

	FileMetadata a;
	a.id = "file-1";
	a.fileName = "foto.png";
	a.size = 324242;
	a.fileType = "image/png";
	a.modified = "2026-06-06T14:00:00Z";

	FileMetadata b;
	b.id = "file-2";
	b.fileName = "note.txt";
	b.size = 12;
	b.fileType = "text/plain";

	return BuildPrepareUpload(info, {a, b}).Dump();
}


static void
TestParseRequest()
{
	std::printf("ParsePrepareUploadRequest...\n");
	IncomingPrepareUpload req = ParsePrepareUploadRequest(MakeRequestBody());

	CHECK(req.sender.alias == "iPhone di Andrea");
	CHECK(req.sender.fingerprint == "abc123");
	CHECK(req.sender.deviceType == "mobile");
	CHECK(req.files.size() == 2);
	CHECK(req.files[0].id == "file-1");
	CHECK(req.files[0].fileName == "foto.png");
	CHECK(req.files[0].size == 324242);
	CHECK(req.files[0].fileType == "image/png");
	CHECK(req.files[0].modified == "2026-06-06T14:00:00Z");
	CHECK(req.files[0].sha256.empty());   // era null
	CHECK(req.files[1].fileName == "note.txt");
}


static void
TestBuildResponseRoundTrip()
{
	std::printf("BuildPrepareUploadResponse round-trip...\n");
	std::map<std::string, std::string> tokens = {
		{"file-1", "tok-A"}, {"file-2", "tok-B"}};
	std::string body = BuildPrepareUploadResponse("sess-1", tokens).Dump();

	// Il MITTENTE deve poterla rileggere: simmetria response <-> request.
	PrepareUploadResult r = ParsePrepareUploadResponse(body);
	CHECK(r.sessionId == "sess-1");
	CHECK(r.fileTokens.size() == 2);
	CHECK(r.fileTokens["file-1"] == "tok-A");
	CHECK(r.fileTokens["file-2"] == "tok-B");
}


// Generatore di token deterministico per asserzioni stabili.
static ReceiveSession::TokenGen
Counter()
{
	auto n = std::make_shared<int>(0);
	return [n]() { return "T" + std::to_string((*n)++); };
}


static void
TestSessionAcceptAll()
{
	std::printf("ReceiveSession: accetta tutto, flusso completo...\n");
	IncomingPrepareUpload req = ParsePrepareUploadRequest(MakeRequestBody());
	ReceiveSession s(Counter());

	PrepareOutcome out = s.Prepare(req);
	CHECK(out.status == PrepareStatus::Accepted);
	CHECK(s.IsActive());
	// Token assegnati ai file (T0, T1), poi sessionId (T2).
	CHECK(out.result.fileTokens.size() == 2);
	CHECK(out.result.sessionId == "T2");
	CHECK(s.SessionId() == "T2");
	CHECK(s.File("file-1") != nullptr);
	CHECK(s.File("file-1")->fileName == "foto.png");

	const std::string& tok1 = out.result.fileTokens["file-1"];
	// Validazioni.
	CHECK(s.ValidateUpload("T2", "file-1", tok1));
	CHECK(!s.ValidateUpload("WRONG", "file-1", tok1));        // sessione errata
	CHECK(!s.ValidateUpload("T2", "file-1", "bad"));          // token errato
	CHECK(!s.ValidateUpload("T2", "ignoto", tok1));           // file ignoto

	// Completamento.
	CHECK(!s.IsComplete());
	CHECK(s.MarkReceived("T2", "file-1"));
	CHECK(!s.IsComplete());
	CHECK(s.MarkReceived("T2", "file-2"));
	CHECK(s.IsComplete());
	// Dopo aver ricevuto, niente doppioni.
	CHECK(!s.ValidateUpload("T2", "file-1", tok1));
}


static void
TestSessionPartialAndBusy()
{
	std::printf("ReceiveSession: accettazione parziale/occupata...\n");
	IncomingPrepareUpload req = ParsePrepareUploadRequest(MakeRequestBody());
	ReceiveSession s(Counter());

	// Accetta solo i .png.
	auto onlyPng = [](const FileMetadata& f) {
		return f.fileType == "image/png";
	};
	PrepareOutcome out = s.Prepare(req, onlyPng);
	CHECK(out.status == PrepareStatus::Accepted);
	CHECK(out.result.fileTokens.size() == 1);
	CHECK(out.result.fileTokens.count("file-1") == 1);
	CHECK(s.File("file-2") == nullptr); // rifiutato: assente dalla sessione

	// Una seconda prepare mentre la prima e' attiva -> occupato.
	PrepareOutcome busy = s.Prepare(req);
	CHECK(busy.status == PrepareStatus::SessionBusy);

	// Cancel libera la sessione.
	CHECK(!s.Cancel("altro-id"));
	CHECK(s.Cancel(s.SessionId()));
	CHECK(!s.IsActive());

	// Ora una nuova prepare riparte.
	PrepareOutcome again = s.Prepare(req, onlyPng);
	CHECK(again.status == PrepareStatus::Accepted);
}


static void
TestSessionNothingAccepted()
{
	std::printf("ReceiveSession: nessun file accettato...\n");
	IncomingPrepareUpload req = ParsePrepareUploadRequest(MakeRequestBody());
	ReceiveSession s(Counter());

	auto rejectAll = [](const FileMetadata&) { return false; };
	PrepareOutcome out = s.Prepare(req, rejectAll);
	CHECK(out.status == PrepareStatus::NothingAccepted);
	CHECK(!s.IsActive());
	CHECK(s.SessionId().empty());
}


static void
TestSessionIpBinding()
{
	std::printf("ReceiveSession: binding all'IP del mittente...\n");
	IncomingPrepareUpload req = ParsePrepareUploadRequest(MakeRequestBody());
	ReceiveSession s(Counter());

	// Sessione legata all'IP 10.0.0.5.
	PrepareOutcome out = s.Prepare(req, ReceiveSession::AcceptPolicy(),
		"10.0.0.5");
	CHECK(out.status == PrepareStatus::Accepted);
	const std::string& tok1 = out.result.fileTokens["file-1"];

	// Upload dallo stesso IP: ok.
	CHECK(s.ValidateUpload("T2", "file-1", tok1, "10.0.0.5"));
	// Upload da un IP diverso: rifiutato anche con token valido.
	CHECK(!s.ValidateUpload("T2", "file-1", tok1, "10.0.0.9"));
	// IP sconosciuto (vuoto): il binding non si applica (retro-compat).
	CHECK(s.ValidateUpload("T2", "file-1", tok1, ""));

	// Senza binding (host vuoto in Prepare) qualunque IP passa.
	ReceiveSession s2(Counter());
	PrepareOutcome out2 = s2.Prepare(req);
	CHECK(out2.status == PrepareStatus::Accepted);
	const std::string& tok2 = out2.result.fileTokens["file-1"];
	CHECK(s2.ValidateUpload("T2", "file-1", tok2, "1.2.3.4"));
}


static void
TestDownloadAccess()
{
	std::printf("DownloadAccessStatus (pin come accesso alternativo)...\n");
	// Identita' ammessa: sempre 0, il PIN e' irrilevante.
	CHECK(DownloadAccessStatus(true, "", "") == 0);
	CHECK(DownloadAccessStatus(true, "1234", "") == 0);
	CHECK(DownloadAccessStatus(true, "1234", "9999") == 0);
	// Non ammessa, nessun PIN configurato: rifiutato.
	CHECK(DownloadAccessStatus(false, "", "") == 403);
	CHECK(DownloadAccessStatus(false, "", "1234") == 403);
	// Non ammessa, PIN configurato: 401 se manca o errato, 0 se corretto.
	CHECK(DownloadAccessStatus(false, "1234", "") == 401);
	CHECK(DownloadAccessStatus(false, "1234", "0000") == 401);
	CHECK(DownloadAccessStatus(false, "1234", "1234") == 0);
}


static void
TestUploadStatus()
{
	std::printf("UploadStatus / Sha256Equal (protocollo v2.2)...\n");
	IncomingPrepareUpload req = ParsePrepareUploadRequest(MakeRequestBody());
	ReceiveSession s(Counter());
	PrepareOutcome out = s.Prepare(req, nullptr, "10.0.0.5");
	const std::string& tok1 = out.result.fileTokens["file-1"];

	CHECK(s.UploadStatus("T2", "file-1", tok1, "10.0.0.5") == 0);
	CHECK(s.UploadStatus("", "file-1", tok1) == 400);   // parametri mancanti
	CHECK(s.UploadStatus("T2", "", tok1) == 400);
	CHECK(s.UploadStatus("T2", "file-1", "") == 400);
	CHECK(s.UploadStatus("ALTRA", "file-1", tok1) == 409); // altra sessione
	CHECK(s.UploadStatus("T2", "file-1", "bad") == 403);   // token errato
	CHECK(s.UploadStatus("T2", "file-1", tok1, "10.0.0.9") == 403); // IP

	// Nessuna sessione attiva: un sessionId qualsiasi e' invalido, non 409.
	ReceiveSession idle(Counter());
	CHECK(idle.UploadStatus("T2", "file-1", "x") == 403);

	const std::string h =
		"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
	std::string upper = h;
	for (char& c : upper) {
		if (c >= 'a' && c <= 'z')
			c -= 32;
	}
	CHECK(Sha256Equal(h, h));
	CHECK(Sha256Equal(upper, h));          // dichiarato in maiuscolo
	CHECK(!Sha256Equal(h.substr(1), h));   // lunghezza diversa
	CHECK(!Sha256Equal(std::string(64, '0'), h));
}


static void
TestUploadInProgress()
{
	std::printf("ReceiveSession: upload paralleli dello stesso file...\n");
	IncomingPrepareUpload req = ParsePrepareUploadRequest(MakeRequestBody());
	ReceiveSession s(Counter());
	PrepareOutcome out = s.Prepare(req);
	const std::string& tok1 = out.result.fileTokens["file-1"];
	CHECK(s.UploadStatus("T2", "file-1", tok1) == 0);
	CHECK(s.BeginUpload("file-1"));
	// Secondo upload dello stesso file mentre il primo e' in corso.
	CHECK(s.UploadStatus("T2", "file-1", tok1) == 403);
	// Fallito: si puo' ritentare.
	s.AbortUpload("T2", "file-1");
	CHECK(s.UploadStatus("T2", "file-1", tok1) == 0);
	CHECK(s.BeginUpload("file-1"));
	CHECK(s.MarkReceived("T2", "file-1"));
	CHECK(s.UploadStatus("T2", "file-1", tok1) == 403);
	// Sessione annullata durante l'upload: MarkReceived lo segnala.
	const std::string& tok2 = out.result.fileTokens["file-2"];
	CHECK(s.UploadStatus("T2", "file-2", tok2) == 0);
	CHECK(s.BeginUpload("file-2"));
	CHECK(s.Cancel("T2"));
	CHECK(!s.MarkReceived("T2", "file-2"));

	// Upload rimasto della sessione annullata che finisce dopo che ne e'
	// partita un'altra con gli stessi fileId: non deve toccare la nuova.
	PrepareOutcome out2 = s.Prepare(req);
	CHECK(out2.status == PrepareStatus::Accepted);
	const std::string& newSession = out2.result.sessionId;
	CHECK(newSession != "T2");
	CHECK(!s.MarkReceived("T2", "file-1"));
	s.AbortUpload("T2", "file-1");
	const std::string& newTok = out2.result.fileTokens["file-1"];
	CHECK(s.UploadStatus(newSession, "file-1", newTok) == 0);
	CHECK(s.BeginUpload("file-1"));
	s.AbortUpload("T2", "file-1"); // vecchia sessione: nessun effetto
	CHECK(s.UploadStatus(newSession, "file-1", newTok) == 403);
	CHECK(s.MarkReceived(newSession, "file-1"));
}


static void
TestSessionSender()
{
	std::printf("ReceiveSession: mittente della sessione...\n");
	IncomingPrepareUpload req = ParsePrepareUploadRequest(MakeRequestBody());
	ReceiveSession s(Counter());
	s.Prepare(req);
	CHECK(s.Sender().alias == "iPhone di Andrea");
	CHECK(s.Sender().fingerprint == "abc123");
	s.Reset();
	CHECK(s.Sender().fingerprint.empty());
}


static void
TestIso8601()
{
	std::printf("ParseIso8601...\n");
	long long t = 0;
	CHECK(ParseIso8601("1970-01-01T00:00:00Z", &t) && t == 0);
	CHECK(ParseIso8601("2021-01-01T12:34:56Z", &t) && t == 1609504496);
	// Frazioni di secondo (formato dell'app ufficiale) ignorate.
	CHECK(ParseIso8601("2021-01-01T12:34:56.789Z", &t) && t == 1609504496);
	// Fuso esplicito, con e senza ':'.
	CHECK(ParseIso8601("2021-01-01T13:34:56+01:00", &t) && t == 1609504496);
	CHECK(ParseIso8601("2021-01-01T07:34:56-0500", &t) && t == 1609504496);
	// Senza fuso: UTC.
	CHECK(ParseIso8601("2021-01-01T12:34:56", &t) && t == 1609504496);
	CHECK(ParseIso8601("2024-02-29T23:59:59Z", &t) && t == 1709251199);
	CHECK(!ParseIso8601("", &t));
	CHECK(!ParseIso8601("2021-13-01T00:00:00Z", &t));
	CHECK(!ParseIso8601("2021-01-01 12:34:56", &t));
	CHECK(!ParseIso8601("2021-01-01T12:34:56Q", &t));
}


static void
TestMessageOf()
{
	std::printf("MessageOf (messaggi di testo)...\n");
	FileMetadata m;
	m.id = "x";
	m.fileName = "x.txt";
	m.fileType = "text/plain";
	m.size = 5;
	m.preview = "ciao!";
	std::string text;
	CHECK(MessageOf({m}, &text) && text == "ciao!");
	FileMetadata t = m;
	t.fileType = "text"; // tipo "text" senza sottotipo: anche questo
	CHECK(MessageOf({t}, nullptr));
	FileMetadata noPreview = m;
	noPreview.preview.clear();
	CHECK(!MessageOf({noPreview}, nullptr)); // .txt normale
	FileMetadata big = m;
	big.size = kMaxMessageBytes + 1;
	CHECK(!MessageOf({big}, nullptr)); // troppo lungo: va come file
	FileMetadata image = m;
	image.fileType = "image/png";
	CHECK(!MessageOf({image}, nullptr));
	CHECK(!MessageOf({m, m}, nullptr)); // piu' file: non e' un messaggio
	CHECK(!MessageOf({}, nullptr));
}


static void
TestHtmlHelpers()
{
	std::printf("HtmlEscape / AttachmentHeader...\n");
	CHECK(HtmlEscape("<a href=\"x\">&'") == "&lt;a href=&quot;x&quot;&gt;&amp;&#39;");
	CHECK(HtmlEscape("foto.png") == "foto.png");
	std::string h = AttachmentHeader("a\"b\r\nX: y.txt");
	CHECK(h.find('\r') == h.size() - 2);  // solo il CRLF finale
	CHECK(h.find('\n') == h.size() - 1);
	CHECK(h.find("filename=\"a_bX: y.txt\"") != std::string::npos);
	CHECK(AttachmentHeader("caff\xC3\xA8.txt").find(
		"filename*=UTF-8''caff%C3%A8.txt") != std::string::npos);
	CHECK(AttachmentHeader("").find("filename=\"file\"") != std::string::npos);
}


static void
TestQueryParsing()
{
	std::printf("ParseQuery / UrlDecode...\n");
	auto q = ParseQuery("sessionId=abc&fileId=file-1&token=t%20x");
	CHECK(q["sessionId"] == "abc");
	CHECK(q["fileId"] == "file-1");
	CHECK(q["token"] == "t x");           // %20 -> spazio

	CHECK(UrlDecode("a%2Fb") == "a/b");
	CHECK(UrlDecode("hello+world") == "hello world");
	CHECK(UrlDecode("%ZZbad") == "%ZZbad"); // sequenza malformata invariata

	// Uso realistico via HttpRequest::Query().
	HttpRequest r;
	r.query = ParseQuery("sessionId=s1&pin=1234");
	CHECK(r.Query("sessionId") == "s1");
	CHECK(r.Query("pin") == "1234");
	CHECK(r.Query("assente").empty());
}


int
main()
{
	TestParseRequest();
	TestBuildResponseRoundTrip();
	TestSessionAcceptAll();
	TestSessionPartialAndBusy();
	TestSessionNothingAccepted();
	TestSessionIpBinding();
	TestDownloadAccess();
	TestUploadStatus();
	TestUploadInProgress();
	TestSessionSender();
	TestIso8601();
	TestMessageOf();
	TestHtmlHelpers();
	TestQueryParsing();

	if (gFailures == 0) {
		std::printf("\nTUTTI I TEST OK\n");
		return 0;
	}
	std::printf("\n%d TEST FALLITI\n", gFailures);
	return 1;
}
