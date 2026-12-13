/*
	PSFlyCast - HTTP(S) with a TLS of the title's own (mbedTLS).

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later

	ps5_tls.h says why. Ported from PSSwanStation's tls_client.cpp (Press5elect),
	with posting and request headers added. The pieces, each from what was
	measured on the console by PSSwanStation or by BlackBearReloaded's
	ps5-native-app-boilerplate (GPL-3.0-or-later, examples/update-check/
	console_curl.c and docs/CURL.md):
	  - names are looked up with sceNetResolver (IPv4, 5 s a try, 2 retries):
	    a title's getaddrinfo resolves to a module it does not load;
	  - the certificate list is /system/common/cert/CA_LIST.cer once the title
	    has the console's root (else under the sandbox's random word);
	  - mbedTLS's randomness is the console's arc4random;
	  - one connection a request, "Connection: close", no compression.
*/
#include "ps5_tls.h"

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/error.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <ps5platform/libc.h>
extern "C"
{
int sceNetPoolCreate(const char *name, int size, int flags);
int sceNetPoolDestroy(int pool);
int sceNetResolverCreate(const char *name, int pool, int flags);
int sceNetResolverStartNtoa(int resolver, const char *hostname, struct in_addr *address, int timeout, int retries,
		int flags);
int sceNetResolverDestroy(int resolver);
const char *sceKernelGetFsSandboxRandomWord(void);
}

// mbedTLS's randomness (MBEDTLS_ENTROPY_HARDWARE_ALT, ps5_mbedtls_config.h).
extern "C" int mbedtls_hardware_poll(void *, unsigned char *output, size_t length, size_t *written)
{
	ps5_arc4random_buf(output, length);
	*written = length;
	return 0;
}

namespace ps5::tls
{
namespace
{
using Clock = std::chrono::steady_clock;

std::mutex mutex;
void (*logger)(const char *) = nullptr;
std::vector<std::string> certificateFiles;
// Lists read as well as the first of those: the title's own copy of
// Mozilla's (assets/cacert.pem), for servers whose root the console's list,
// fixed with its firmware, does not have yet.
std::vector<std::string> extraFiles;
std::string agent = "PSFlyCast";

void say(const char *format, ...) __attribute__((format(printf, 1, 2)));
void say(const char *format, ...)
{
	if (logger == nullptr)
		return;
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	logger(line);
}

std::string mbedError(int code)
{
	char text[160];
	mbedtls_strerror(code, text, sizeof(text));
	char line[200];
	snprintf(line, sizeof(line), "%s (-%#x)", text, (unsigned)-code);
	return line;
}

// What every connection shares, made once.
struct Shared
{
	bool tried = false, ready = false;
	std::string failure;
	mbedtls_ctr_drbg_context drbg;
	mbedtls_x509_crt ca;
	mbedtls_ssl_config config;
	int certificates = 0;
} shared;

int drbgEntropy(void *, unsigned char *output, size_t length)
{
	size_t written = 0;
	return mbedtls_hardware_poll(nullptr, output, length, &written);
}

bool readWhole(const std::string& path, std::vector<unsigned char>& out)
{
	FILE *file = fopen(path.c_str(), "rb");
	if (file == nullptr)
		return false;
	out.clear();
	unsigned char block[65536];
	size_t n;
	while ((n = fread(block, 1, sizeof(block), file)) > 0)
		out.insert(out.end(), block, block + n);
	fclose(file);
	return !out.empty();
}

// The certificates of a file: PEM (any number), or DER certificates one after
// another (each an ASN.1 SEQUENCE with its length).
int parseCertificates(mbedtls_x509_crt& chain, std::vector<unsigned char> data)
{
	int count = 0;
	static const char pemMark[] = "-----BEGIN CERTIFICATE-----";
	if (std::search(data.begin(), data.end(), pemMark, pemMark + sizeof(pemMark) - 1) != data.end())
	{
		data.push_back(0);	// mbedTLS reads PEM as a C string
		const int failed = mbedtls_x509_crt_parse(&chain, data.data(), data.size());
		for (mbedtls_x509_crt *c = &chain; c != nullptr && c->raw.len != 0; c = c->next)
			count++;
		if (failed > 0)
			say("tls: %d certificate(s) of the list could not be read", failed);
		return count;
	}
	size_t at = 0;
	while (at + 4 <= data.size())
	{
		if (data[at] != 0x30)
			break;
		size_t length = 0, header = 2;
		const unsigned char first = data[at + 1];
		if (first < 0x80)
			length = first;
		else
		{
			const unsigned bytes = first & 0x7f;
			if (bytes == 0 || bytes > 4 || at + 2 + bytes > data.size())
				break;
			for (unsigned i = 0; i < bytes; i++)
				length = (length << 8) | data[at + 2 + i];
			header = 2 + bytes;
		}
		const size_t total = header + length;
		if (at + total > data.size())
			break;
		if (mbedtls_x509_crt_parse_der(&chain, data.data() + at, total) == 0)
			count++;
		at += total;
	}
	return count;
}

std::vector<std::string> defaultCertificateFiles()
{
	std::vector<std::string> files;
	files.push_back("/system/common/cert/CA_LIST.cer");
	if (const char *word = sceKernelGetFsSandboxRandomWord(); word != nullptr && word[0] != 0)
		files.push_back(std::string("/") + word + "/common/cert/CA_LIST.cer");
	return files;
}

bool setUp()
{
	Shared& s = shared;
	if (s.tried)
		return s.ready;
	s.tried = true;
	const psa_status_t psa = psa_crypto_init();
	if (psa != PSA_SUCCESS)
	{
		s.failure = "PSA crypto could not start (" + std::to_string((int)psa) + ")";
		say("tls: %s", s.failure.c_str());
		return false;
	}
	mbedtls_ctr_drbg_init(&s.drbg);
	mbedtls_x509_crt_init(&s.ca);
	mbedtls_ssl_config_init(&s.config);
	static const char personal[] = "PSFlyCast TLS";
	int r = mbedtls_ctr_drbg_seed(&s.drbg, drbgEntropy, nullptr, (const unsigned char *)personal, sizeof(personal) - 1);
	if (r != 0)
	{
		s.failure = "no randomness: " + mbedError(r);
		say("tls: %s", s.failure.c_str());
		return false;
	}
	const std::vector<std::string> files = certificateFiles.empty() ? defaultCertificateFiles() : certificateFiles;
	std::string used;
	for (const std::string& file : files)
	{
		std::vector<unsigned char> data;
		if (!readWhole(file, data))
			continue;
		s.certificates = parseCertificates(s.ca, data);
		if (s.certificates > 0)
		{
			used = file;
			break;
		}
	}
	for (const std::string& file : extraFiles)
	{
		std::vector<unsigned char> data;
		if (!readWhole(file, data))
			continue;
		const int before = s.certificates;
		s.certificates = std::max(parseCertificates(s.ca, data), s.certificates);
		used += (used.empty() ? "" : " and ") + file + " (" + std::to_string(s.certificates - before) + " more)";
	}
	if (s.certificates == 0)
	{
		s.failure = "no certificate list could be read";
		std::string tried;
		for (const std::string& file : files)
			tried += (tried.empty() ? "" : ", ") + file;
		say("tls: %s (tried %s)", s.failure.c_str(), tried.c_str());
		return false;
	}
	r = mbedtls_ssl_config_defaults(&s.config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
			MBEDTLS_SSL_PRESET_DEFAULT);
	if (r != 0)
	{
		s.failure = "no TLS configuration: " + mbedError(r);
		say("tls: %s", s.failure.c_str());
		return false;
	}
	mbedtls_ssl_conf_authmode(&s.config, MBEDTLS_SSL_VERIFY_REQUIRED);
	mbedtls_ssl_conf_ca_chain(&s.config, &s.ca, nullptr);
	mbedtls_ssl_conf_rng(&s.config, mbedtls_ctr_drbg_random, &s.drbg);
	say("tls: mbedTLS %s ready, %d certificates from %s", MBEDTLS_VERSION_STRING, s.certificates, used.c_str());
	s.ready = true;
	return true;
}

struct Url
{
	bool secure = true;
	std::string host;
	int port = 443;
	std::string path = "/";
};

bool parseUrl(const std::string& text, Url& url)
{
	size_t rest;
	if (text.compare(0, 8, "https://") == 0)
	{
		url.secure = true;
		url.port = 443;
		rest = 8;
	}
	else if (text.compare(0, 7, "http://") == 0)
	{
		url.secure = false;
		url.port = 80;
		rest = 7;
	}
	else
		return false;
	const size_t slash = text.find_first_of("/?#", rest);
	std::string authority = text.substr(rest, slash == std::string::npos ? std::string::npos : slash - rest);
	url.path = slash == std::string::npos ? "/" : text.substr(slash);
	if (url.path[0] != '/')
		url.path = "/" + url.path;
	if (const size_t hash = url.path.find('#'); hash != std::string::npos)
		url.path.resize(hash);
	if (const size_t at = authority.rfind('@'); at != std::string::npos)
		authority = authority.substr(at + 1);
	if (const size_t colon = authority.rfind(':'); colon != std::string::npos && authority.find(']') == std::string::npos)
	{
		url.port = atoi(authority.c_str() + colon + 1);
		authority.resize(colon);
	}
	url.host = authority;
	return !url.host.empty() && url.port > 0 && url.port < 65536;
}

// The address of `host`, IPv4.
bool lookUp(const std::string& host, in_addr& address, std::string& why)
{
	if (inet_pton(AF_INET, host.c_str(), &address) == 1)
		return true;
	const int pool = sceNetPoolCreate("psflycast-dns", 16 * 1024, 0);
	if (pool < 0)
	{
		why = "no memory for the name lookup";
		return false;
	}
	bool ok = false;
	const int resolver = sceNetResolverCreate("psflycast-dns", pool, 0);
	if (resolver >= 0)
	{
		const int r = sceNetResolverStartNtoa(resolver, host.c_str(), &address, 5 * 1000 * 1000, 2, 0);
		ok = r >= 0;
		if (!ok)
		{
			char text[96];
			snprintf(text, sizeof(text), "%s could not be looked up (%#x)", host.c_str(), (unsigned)r);
			why = text;
		}
		sceNetResolverDestroy(resolver);
	}
	else
		why = "no name resolver";
	sceNetPoolDestroy(pool);
	return ok;
}

void setWaits(int fd, unsigned seconds)
{
	timeval limit{};
	limit.tv_sec = seconds == 0 ? 1 : seconds;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
}

// A connected socket, or -1.
int connectTo(const in_addr& address, int port, unsigned seconds, std::string& why)
{
	const int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
	{
		why = "no socket (" + std::string(strerror(errno)) + ")";
		return -1;
	}
	setWaits(fd, seconds);
	const int one = 1;
	setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#if defined(SO_NOSIGPIPE)
	setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
	sockaddr_in target{};
	target.sin_family = AF_INET;
	target.sin_port = htons((uint16_t)port);
	target.sin_addr = address;
	target.sin_len = sizeof(target);
	// Without waiting longer than asked where the socket can be made
	// non-blocking (a title in its sandbox may not); else a plain connect.
	const int flags = fcntl(fd, F_GETFL, 0);
	const bool waitable = flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
	int r = connect(fd, (const sockaddr *)&target, sizeof(target));
	if (r != 0 && waitable && (errno == EINPROGRESS || errno == EWOULDBLOCK))
	{
		pollfd ready{ fd, POLLOUT, 0 };
		const int state = poll(&ready, 1, (int)(seconds * 1000));
		if (state == 1)
		{
			int error = 0;
			socklen_t length = sizeof(error);
			getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length);
			r = error == 0 ? 0 : -1;
			errno = error;
		}
		else
		{
			if (state == 0)
				errno = ETIMEDOUT;
			r = -1;
		}
	}
	if (waitable)
		fcntl(fd, F_SETFL, flags);
	if (r != 0)
	{
		char text[128];
		snprintf(text, sizeof(text), "no connection to port %d (%s)", port, strerror(errno));
		why = text;
		close(fd);
		return -1;
	}
	return fd;
}

int sendAll(void *context, const unsigned char *data, size_t length)
{
	const int fd = *(int *)context;
#if defined(MSG_NOSIGNAL)
	const ssize_t n = send(fd, data, length, MSG_NOSIGNAL);
#else
	const ssize_t n = send(fd, data, length, 0);
#endif
	if (n >= 0)
		return (int)n;
	if (errno == EINTR)
		return MBEDTLS_ERR_SSL_WANT_WRITE;
	return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

// The server broke the connection off (mbedTLS's MBEDTLS_ERR_NET_CONN_RESET): not an end.
constexpr int ConnectionReset = -0x0050;

int receive(void *context, unsigned char *data, size_t length)
{
	const int fd = *(int *)context;
	const ssize_t n = recv(fd, data, length, 0);
	if (n >= 0)
		return (int)n;
	if (errno == EINTR)
		return MBEDTLS_ERR_SSL_WANT_READ;
	if (errno == EAGAIN || errno == EWOULDBLOCK)
		return MBEDTLS_ERR_SSL_TIMEOUT;
	if (errno == ECONNRESET)
		return ConnectionReset;
	return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

// One connection, plain or TLS, read through a small buffer.
class Connection
{
public:
	~Connection() { close(); }

	bool open(const Url& url, unsigned seconds, Clock::time_point deadline, std::string& why)
	{
		m_deadline = deadline;
		in_addr address{};
		if (!lookUp(url.host, address, why))
			return false;
		m_fd = connectTo(address, url.port, seconds, why);
		if (m_fd < 0)
			return false;
		m_secure = url.secure;
		if (!m_secure)
			return true;
		if (!setUp())
		{
			why = "TLS is not available: " + shared.failure;
			return false;
		}
		mbedtls_ssl_init(&m_ssl);
		m_sslMade = true;
		int r = mbedtls_ssl_setup(&m_ssl, &shared.config);
		if (r == 0)
			r = mbedtls_ssl_set_hostname(&m_ssl, url.host.c_str());
		if (r != 0)
		{
			why = "TLS could not be set up: " + mbedError(r);
			return false;
		}
		mbedtls_ssl_set_bio(&m_ssl, &m_fd, sendAll, receive, nullptr);
		while ((r = mbedtls_ssl_handshake(&m_ssl)) != 0)
		{
			if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
			{
				if (Clock::now() > m_deadline)
				{
					why = "the TLS handshake took too long";
					return false;
				}
				continue;
			}
			if (r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)
			{
				char reasons[256];
				mbedtls_x509_crt_verify_info(reasons, sizeof(reasons), "", mbedtls_ssl_get_verify_result(&m_ssl));
				for (char *c = reasons; *c; c++)
					if (*c == '\n')
						*c = ';';
				why = std::string("the server's certificate was refused: ") + reasons;
			}
			else
				why = "the TLS handshake failed: " + mbedError(r);
			return false;
		}
		return true;
	}

	bool write(const std::string& text, std::string& why)
	{
		size_t done = 0;
		while (done < text.size())
		{
			int n;
			if (m_secure)
				n = mbedtls_ssl_write(&m_ssl, (const unsigned char *)text.data() + done, text.size() - done);
			else
				n = sendAll(&m_fd, (const unsigned char *)text.data() + done, text.size() - done);
			if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE)
				continue;
			if (n <= 0)
			{
				why = "the request could not be sent";
				return false;
			}
			done += (size_t)n;
		}
		return true;
	}

	// Up to `length` bytes: their count, 0 at the end of the answer, -1 on an error.
	int read(unsigned char *data, size_t length, std::string& why)
	{
		if (m_held < m_have)
		{
			const size_t n = std::min(length, m_have - m_held);
			memcpy(data, m_buffer + m_held, n);
			m_held += n;
			return (int)n;
		}
		return rawRead(data, length, why);
	}

	// Whether a reset of the connection is the end of the answer (one that runs to the close).
	void resetEnds(bool ends) { m_resetEnds = ends; }

	// A line ending in CRLF (without it), for headers and chunk sizes.
	bool readLine(std::string& line, std::string& why)
	{
		line.clear();
		for (;;)
		{
			if (m_held == m_have)
			{
				m_held = m_have = 0;
				const int n = rawRead(m_buffer, sizeof(m_buffer), why);
				if (n <= 0)
				{
					if (n == 0)
						why = "the answer ended early";
					return false;
				}
				m_have = (size_t)n;
			}
			const char c = (char)m_buffer[m_held++];
			if (c == '\n')
			{
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				return true;
			}
			line += c;
			if (line.size() > 16384)
			{
				why = "a line of the answer is too long";
				return false;
			}
		}
	}

private:
	int rawRead(unsigned char *data, size_t length, std::string& why)
	{
		for (;;)
		{
			if (Clock::now() > m_deadline)
			{
				why = "the server took too long";
				return -1;
			}
			int n;
			if (m_secure)
				n = mbedtls_ssl_read(&m_ssl, data, length);
			else
				n = receive(&m_fd, data, length);
			if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE)
				continue;
			// TLS 1.3: the server's tickets come as data is waited for.
			if (n == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
				continue;
			// The end, also from a server that closes without TLS's goodbye, as browsers take it.
			if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || n == MBEDTLS_ERR_SSL_CONN_EOF || n == 0)
				return 0;
			if (n == MBEDTLS_ERR_SSL_TIMEOUT)
			{
				why = "the server took too long";
				return -1;
			}
			if (n == ConnectionReset)
			{
				// An answer that runs to the close, part of it read: a server that resets rather
				// than closes has ended it (as a close without TLS's goodbye is taken above).
				if (m_resetEnds)
					return 0;
				why = "the server broke the connection off";
				return -1;
			}
			if (n < 0)
			{
				why = m_secure ? "reading the answer failed: " + mbedError(n) : "reading the answer failed";
				return -1;
			}
			return n;
		}
	}

	void close()
	{
		if (m_sslMade)
		{
			if (m_fd >= 0)
				mbedtls_ssl_close_notify(&m_ssl);
			mbedtls_ssl_free(&m_ssl);
			m_sslMade = false;
		}
		if (m_fd >= 0)
			::close(m_fd);
		m_fd = -1;
	}

	int m_fd = -1;
	bool m_secure = false, m_sslMade = false, m_resetEnds = false;
	mbedtls_ssl_context m_ssl;
	Clock::time_point m_deadline;
	unsigned char m_buffer[16384];
	size_t m_held = 0, m_have = 0;
};

std::string lower(std::string text)
{
	for (char& c : text)
		c = (char)tolower((unsigned char)c);
	return text;
}

std::string trim(const std::string& text)
{
	size_t a = 0, b = text.size();
	while (a < b && (text[a] == ' ' || text[a] == '\t'))
		a++;
	while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t'))
		b--;
	return text.substr(a, b - a);
}

std::string resolveLocation(const Url& from, const std::string& location)
{
	if (location.compare(0, 7, "http://") == 0 || location.compare(0, 8, "https://") == 0)
		return location;
	const std::string origin = std::string(from.secure ? "https://" : "http://") + from.host +
			((from.secure && from.port == 443) || (!from.secure && from.port == 80) ? "" : ":" + std::to_string(from.port));
	if (location.compare(0, 2, "//") == 0)
		return std::string(from.secure ? "https:" : "http:") + location;
	if (!location.empty() && location[0] == '/')
		return origin + location;
	// "?q" and "#f" belong to the address's own path.
	if (!location.empty() && (location[0] == '?' || location[0] == '#'))
		return origin + from.path.substr(0, location[0] == '?' ? from.path.find('?') : std::string::npos) + location;
	std::string base = from.path.substr(0, from.path.find('?'));
	base.resize(base.rfind('/') + 1);
	return origin + base + location;
}

// Makes the request, following redirects; `body` is given the answer's body
// in pieces and stops it by answering false. The final status, or -1.
// `resetEnds`: a reset ends a body that runs to the close (see below), for a caller that checks
// what it got is whole; without it such a reset is an error.
int request(const char *startMethod, const std::string& start, const std::vector<std::pair<std::string, std::string>>& headers,
		const void *payload, size_t payloadSize, unsigned seconds, bool wholeTime, uint64_t *announced,
		const std::function<bool(int status, const unsigned char *data, size_t length)>& body, std::string& why,
		bool resetEnds)
{
	std::string current = start;
	std::string method = startMethod;
	bool posting = payloadSize != 0 || method == "POST";
	// What is sent; a redirect to another server is not given what was for the first.
	std::vector<std::pair<std::string, std::string>> sentHeaders = headers;
	Url previous;
	const auto began = Clock::now();
	for (int hop = 0; hop < 8; hop++)
	{
		Url url;
		if (!parseUrl(current, url))
		{
			why = "not an http(s) address";
			return -1;
		}
		if (hop > 0)
		{
			if (previous.secure && !url.secure)
			{
				why = "a redirect from https to plain http is not followed";
				return -1;
			}
			if (lower(url.host) != lower(previous.host) || url.port != previous.port || url.secure != previous.secure)
			{
				if (posting && payloadSize != 0)
				{
					why = "a redirect that would post to another server is not followed";
					return -1;
				}
				sentHeaders.erase(std::remove_if(sentHeaders.begin(), sentHeaders.end(), [](const auto& h) {
					const std::string name = lower(h.first);
					return name == "authorization" || name == "cookie" || name == "proxy-authorization";
				}), sentHeaders.end());
			}
		}
		previous = url;
		const auto deadline = wholeTime ? began + std::chrono::seconds(seconds)
										: Clock::now() + std::chrono::hours(24);
		Connection connection;
		if (!connection.open(url, seconds, deadline, why))
			return -1;
		const bool defaultPort = (url.secure && url.port == 443) || (!url.secure && url.port == 80);
		// The request's own headers take the place of these of the same name.
		auto given = [&](const char *name) {
			for (const auto& h : sentHeaders)
				if (lower(h.first) == name)
					return true;
			return false;
		};
		std::string head = method + " " + url.path + " HTTP/1.1\r\nHost: " + url.host +
				(defaultPort ? "" : ":" + std::to_string(url.port)) + "\r\n";
		if (!given("user-agent"))
			head += "User-Agent: " + agent + "\r\n";
		if (!given("accept"))
			head += "Accept: */*\r\n";
		head += "Accept-Encoding: identity\r\nConnection: close\r\n";
		for (const auto& h : sentHeaders)
		{
			const std::string name = lower(h.first);
			if (name == "host" || name == "connection" || name == "accept-encoding" || name == "content-length")
				continue;
			head += h.first + ": " + h.second + "\r\n";
		}
		if (posting)
			head += "Content-Length: " + std::to_string(payloadSize) + "\r\n";
		head += "\r\n";
		if (posting && payloadSize != 0)
			head.append((const char *)payload, payloadSize);
		if (!connection.write(head, why))
			return -1;
		std::string line;
		int status = -1;
		bool chunked = false;
		int64_t length = -1;
		std::string location;
		// 1xx before the real answer (100 Continue, 103 Early Hints): its headers are read, then
		// the next answer on the same connection. A few, not for ever.
		for (int interim = 0; status < 200; interim++)
		{
			if (interim == 8)
			{
				why = "the server gave no answer but interim ones";
				return -1;
			}
			if (!connection.readLine(line, why))
				return -1;
			// "HTTP/1.1 200 OK"
			status = -1;
			if (line.compare(0, 5, "HTTP/") == 0)
			{
				const size_t space = line.find(' ');
				if (space != std::string::npos)
					status = atoi(line.c_str() + space + 1);
			}
			if (status < 100 || status == 101)
			{
				why = "not an HTTP answer";
				return -1;
			}
			chunked = false;
			length = -1;
			location.clear();
			for (;;)
			{
				if (!connection.readLine(line, why))
					return -1;
				if (line.empty())
					break;
				const size_t colon = line.find(':');
				if (colon == std::string::npos)
					continue;
				const std::string name = lower(trim(line.substr(0, colon)));
				const std::string value = trim(line.substr(colon + 1));
				if (name == "transfer-encoding")
					chunked = lower(value).find("chunked") != std::string::npos;
				else if (name == "content-length")
				{
					char *end = nullptr;
					length = strtoll(value.c_str(), &end, 10);
					if (end == value.c_str() || *end != '\0' || length < 0)
					{
						why = "the answer's length could not be read";
						return -1;
					}
				}
				else if (name == "location")
					location = value;
			}
		}
		if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) && !location.empty())
		{
			// A control character (a lone CR, a NUL) would go into the next request's head.
			if (std::any_of(location.begin(), location.end(), [](char c) { return (unsigned char)c < 0x20 || c == 0x7f; }))
			{
				why = "the server redirected to an address with a control character in it";
				return -1;
			}
			current = resolveLocation(url, location);
			// 301, 302 and 303 go on as a GET, as browsers do; 307 and 308 keep the method and its body.
			if (status != 307 && status != 308)
			{
				method = "GET";
				posting = false;
				payloadSize = 0;
			}
			continue;
		}
		if (announced != nullptr)
			*announced = !chunked && length > 0 ? (uint64_t)length : 0;
		unsigned char block[16384];
		if (chunked)
		{
			for (;;)
			{
				if (!connection.readLine(line, why))
					return -1;
				// Hexadecimal, then perhaps ";" and extensions.
				char *end = nullptr;
				const uint64_t size = strtoull(line.c_str(), &end, 16);
				while (*end == ' ' || *end == '\t')
					end++;
				if (end == line.c_str() || !isxdigit((unsigned char)line[0]) || (*end != '\0' && *end != ';'))
				{
					why = "a chunk's size could not be read";
					return -1;
				}
				if (size == 0)
				{
					// Trailers, then the empty line.
					while (connection.readLine(line, why) && !line.empty())
						;
					break;
				}
				uint64_t left = size;
				while (left > 0)
				{
					const int n = connection.read(block, (size_t)std::min<uint64_t>(left, sizeof(block)), why);
					if (n <= 0)
					{
						if (n == 0)
							why = "the answer ended early";
						return -1;
					}
					left -= (uint64_t)n;
					if (!body(status, block, (size_t)n))
						return status;
				}
				if (!connection.readLine(line, why))
					return -1;
			}
			return status;
		}
		uint64_t left = length >= 0 ? (uint64_t)length : UINT64_MAX;
		bool some = false;
		while (left > 0)
		{
			// Neither a length nor chunks: the close ends it, and so does a reset once some of
			// the body came (a server that resets as it closes), when the caller checks that what
			// came is whole (resetEnds: the update's ZIP, a cover). With a length, a reset is an error.
			connection.resetEnds(resetEnds && length < 0 && some);
			const int n = connection.read(block, (size_t)std::min<uint64_t>(left, sizeof(block)), why);
			if (n < 0)
				return -1;
			if (n == 0)
			{
				if (length >= 0)
				{
					why = "the answer ended early";
					return -1;
				}
				break;
			}
			left -= (uint64_t)n;
			some = true;
			if (!body(status, block, (size_t)n))
				return status;
		}
		return status;
	}
	why = "too many redirects";
	return -1;
}
}

void addCertificateFile(const std::string& file)
{
	std::lock_guard<std::mutex> lock(mutex);
	if (std::find(extraFiles.begin(), extraFiles.end(), file) == extraFiles.end())
		extraFiles.push_back(file);
}

void setUserAgent(const std::string& value)
{
	std::lock_guard<std::mutex> lock(mutex);
	agent = value;
}

void setLog(void (*log)(const char *message))
{
	std::lock_guard<std::mutex> lock(mutex);
	logger = log;
}

int request(const char *method, const std::string& url, const std::vector<std::pair<std::string, std::string>>& headers,
		const void *body, size_t bodySize, std::vector<uint8_t>& out, unsigned seconds, bool anyStatus, std::string *why,
		bool resetEnds)
{
	std::lock_guard<std::mutex> lock(mutex);
	out.clear();
	std::string reason;
	bool tooLarge = false;
	const size_t limit = 8u << 20;
	const int status = request(method, url, headers, body, bodySize, seconds, true, nullptr,
			[&](int code, const unsigned char *data, size_t length) {
				const bool success = code >= 200 && code < 300;
				if (!success && !anyStatus)
					return false;
				const size_t most = success ? limit : (size_t)(64u << 10);
				if (out.size() + length > most)
				{
					tooLarge = success;
					out.insert(out.end(), data, data + (most - out.size()));
					return false;
				}
				out.insert(out.end(), data, data + length);
				return true;
			},
			reason, resetEnds);
	if (tooLarge)
	{
		reason = "the answer is larger than " + std::to_string(limit) + " bytes";
		out.clear();
		if (why != nullptr)
			*why = reason;
		return -1;
	}
	if (status < 0)
	{
		out.clear();
		if (why != nullptr)
			*why = reason;
	}
	return status;
}

int download(const std::string& url, const std::string& path, const std::function<bool(uint64_t done)>& progress,
		std::string *why, bool resetEnds)
{
	std::lock_guard<std::mutex> lock(mutex);
	std::string reason;
	FILE *file = nullptr;
	uint64_t done = 0, total = 0;
	bool ok = true, stopped = false;
	std::vector<unsigned char> held;
	held.reserve(1 << 20);
	// Each wait has a minute; the whole of it may take as long as it takes.
	const int status = request("GET", url, {}, nullptr, 0, 60, false, &total,
			[&](int code, const unsigned char *data, size_t length) {
				if (code != 200)
					return false;
				if (file == nullptr)
				{
					file = fopen(path.c_str(), "wb");
					if (file == nullptr)
					{
						reason = "the file could not be made";
						ok = false;
						return false;
					}
				}
				held.insert(held.end(), data, data + length);
				done += length;
				// Written in pieces of a megabyte: a small write costs the
				// console's storage as much as a large one.
				if (held.size() >= (1u << 20))
				{
					if (fwrite(held.data(), 1, held.size(), file) != held.size())
					{
						reason = "the file could not be written";
						ok = false;
						return false;
					}
					held.clear();
				}
				if (progress && !progress(done))
				{
					reason = "stopped";
					stopped = true;
					ok = false;
					return false;
				}
				return true;
			},
			reason, resetEnds);
	if (file == nullptr && status == 200 && ok)
		file = fopen(path.c_str(), "wb");	// an empty answer
	if (file != nullptr)
	{
		if (ok && !held.empty() && fwrite(held.data(), 1, held.size(), file) != held.size())
			ok = false;
		ok = fclose(file) == 0 && ok;
	}
	ok = ok && status == 200 && (total == 0 || done == total);
	if (!ok)
	{
		if (file != nullptr)
			unlink(path.c_str());
		if (why != nullptr)
			*why = reason;
		if (stopped)
			return -2;
		return status == 200 ? -1 : status;
	}
	chmod(path.c_str(), 0666);
	return 200;
}
}
