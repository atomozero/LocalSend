// Supporto portabile per IHttpServer: decodifica percentuale e parsing della
// query string. Niente socket, niente BeAPI: pura manipolazione di stringhe,
// quindi compilabile e testabile su qualunque host (non solo Haiku).
#include "net/IHttpServer.h"

#include <cctype>
#include <cstring>

namespace LocalSend {

namespace {

int
HexValue(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

} // namespace


std::string
UrlDecode(const std::string& s)
{
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size(); ++i) {
		char c = s[i];
		if (c == '+') {
			out += ' ';
		} else if (c == '%' && i + 2 < s.size()) {
			int hi = HexValue(s[i + 1]);
			int lo = HexValue(s[i + 2]);
			if (hi >= 0 && lo >= 0) {
				out += static_cast<char>((hi << 4) | lo);
				i += 2;
			} else {
				out += c; // sequenza malformata: lascia il '%' cosi' com'e'
			}
		} else {
			out += c;
		}
	}
	return out;
}


std::map<std::string, std::string>
ParseQuery(const std::string& queryString)
{
	std::map<std::string, std::string> out;
	size_t i = 0;
	while (i < queryString.size()) {
		size_t amp = queryString.find('&', i);
		if (amp == std::string::npos)
			amp = queryString.size();
		std::string pair = queryString.substr(i, amp - i);
		if (!pair.empty()) {
			size_t eq = pair.find('=');
			if (eq == std::string::npos) {
				out[UrlDecode(pair)] = "";
			} else {
				out[UrlDecode(pair.substr(0, eq))]
					= UrlDecode(pair.substr(eq + 1));
			}
		}
		i = amp + 1;
	}
	return out;
}


std::string
HtmlEscape(const std::string& text)
{
	std::string out;
	out.reserve(text.size());
	for (char c : text) {
		switch (c) {
			case '&': out += "&amp;"; break;
			case '<': out += "&lt;"; break;
			case '>': out += "&gt;"; break;
			case '"': out += "&quot;"; break;
			case '\'': out += "&#39;"; break;
			default: out += c;
		}
	}
	return out;
}


std::string
AttachmentHeader(const std::string& fileName)
{
	static const char* hex = "0123456789ABCDEF";
	std::string ascii;
	std::string encoded;
	for (unsigned char c : fileName) {
		// filename=: solo ASCII stampabile senza " e \, il resto diventa _.
		if (c >= 0x20 && c < 0x7f && c != '"' && c != '\\')
			ascii += static_cast<char>(c);
		else if (c >= 0x80 || c == '"' || c == '\\')
			ascii += '_';
		// filename*: attr-char di RFC 5987 in chiaro, tutto il resto %XX.
		if (std::isalnum(c) || std::strchr("!#$&+-.^_`|~", c) != nullptr) {
			encoded += static_cast<char>(c);
		} else {
			encoded += '%';
			encoded += hex[c >> 4];
			encoded += hex[c & 0x0f];
		}
	}
	if (ascii.empty())
		ascii = "file";
	return "Content-Disposition: attachment; filename=\"" + ascii
		+ "\"; filename*=UTF-8''" + encoded + "\r\n";
}


int
DownloadAccessStatus(bool identityAllowed, const std::string& configuredPin,
	const std::string& queryPin)
{
	if (identityAllowed)
		return 0; // gia' autorizzato per identita': nessun PIN richiesto
	if (!configuredPin.empty())
		return queryPin == configuredPin ? 0 : 401; // PIN richiesto/errato
	return 403; // nessuna identita', nessun PIN configurato: rifiutato
}

} // namespace LocalSend
