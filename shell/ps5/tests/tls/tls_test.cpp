/*
	PSFlyCast - the title's own HTTPS client (ps5_tls.cpp) on a PC, against server.py: answers of
	every shape, well made or broken, over TLS 1.3, TLS 1.2 and plain HTTP, and the certificate
	checks. Modelled on PSSwanStation's tests/tls (Press5elect).

	tls_test <CA file the client trusts> <tls port> <tls 1.2 port> <untrusted port> <plain port> <work folder>

	The console's name lookup (sceNetResolver*) is stubbed: "localhost" is 127.0.0.1, any other
	name is not found. Prints "tls: N checks passed"; a failure makes the exit status non-zero.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
*/
#include "ps5_tls.h"

#include <arpa/inet.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <netinet/in.h>
#include <string>
#include <sys/random.h>
#include <sys/stat.h>
#include <vector>

// ---- the console's names ps5_tls.cpp asks for
extern "C"
{
int sceNetPoolCreate(const char *, int, int)
{
	return 1;
}
int sceNetPoolDestroy(int)
{
	return 0;
}
int sceNetResolverCreate(const char *, int, int)
{
	return 2;
}
int sceNetResolverStartNtoa(int, const char *hostname, struct in_addr *address, int, int, int)
{
	if (strcmp(hostname, "localhost") != 0)
		return (int)0x804101e1;	// the console's "not found"
	address->s_addr = htonl(INADDR_LOOPBACK);
	return 0;
}
int sceNetResolverDestroy(int)
{
	return 0;
}
const char *sceKernelGetFsSandboxRandomWord(void)
{
	return "";
}
void ps5_arc4random_buf(void *buffer, size_t bytes)
{
	unsigned char *to = static_cast<unsigned char *>(buffer);
	while (bytes > 0)
	{
		const ssize_t n = getrandom(to, bytes, 0);
		if (n <= 0)
			abort();
		to += n;
		bytes -= (size_t)n;
	}
}
}

namespace
{
int checks = 0, failed = 0;
bool tlsReady = false;	// the log said mbedTLS is ready, with the test's certificate

void expect(bool ok, const std::string& what, const std::string& detail = "")
{
	checks++;
	if (!ok)
	{
		failed++;
		fprintf(stderr, "FAILED: %s%s%s\n", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
	}
}

struct Answer
{
	int status = 0;
	std::string body, why;
	double seconds = 0;
};

Answer ask(const std::string& url, const char *method = "GET", const std::string& payload = "", bool anyStatus = false,
		std::vector<std::pair<std::string, std::string>> headers = {}, bool resetEnds = false)
{
	Answer a;
	std::vector<uint8_t> out;
	const auto began = std::chrono::steady_clock::now();
	a.status = ps5::tls::request(method, url, headers, payload.empty() ? nullptr : payload.data(), payload.size(), out,
			8, anyStatus, &a.why, resetEnds);
	a.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
	a.body.assign(out.begin(), out.end());
	return a;
}

std::string show(const Answer& a)
{
	return "status " + std::to_string(a.status) + ", " + std::to_string(a.body.size()) + " bytes, why \"" + a.why + "\"";
}

bool has(const std::string& text, const char *part)
{
	return text.find(part) != std::string::npos;
}

void ok(const std::string& name, const Answer& a, const std::string& body)
{
	expect(a.status == 200 && a.body == body, name, show(a) + (a.body.size() < 100 ? ": " + a.body : ""));
}

void refused(const std::string& name, const Answer& a, const char *because)
{
	expect(a.status == -1 && a.body.empty() && has(a.why, because), name, show(a));
}

std::string bigBody()
{
	std::string big(3 * 1024 * 1024 + 123, '\0');
	for (size_t i = 0; i < big.size(); i++)
		big[i] = (char)((i * 7 + 3) & 0xFF);
	return big;
}

std::string readFile(const std::string& path)
{
	std::string out;
	if (FILE *f = fopen(path.c_str(), "rb"))
	{
		char block[65536];
		size_t n;
		while ((n = fread(block, 1, sizeof(block), f)) > 0)
			out.append(block, n);
		fclose(f);
	}
	return out;
}

bool exists(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0;
}
} // namespace

int main(int argc, char **argv)
{
	if (argc != 7)
	{
		fprintf(stderr, "tls_test CA tls-port tls12-port untrusted-port plain-port work-folder\n");
		return 2;
	}
	const std::string ca = argv[1], work = argv[6];
	const std::string tls = "https://localhost:" + std::string(argv[2]);
	const std::string tls12 = "https://localhost:" + std::string(argv[3]);
	const std::string untrusted = "https://localhost:" + std::string(argv[4]);
	const std::string plain = "http://localhost:" + std::string(argv[5]);
	ps5::tls::setLog([](const char *line) {
		if (strstr(line, "ready, 1 certificates") != nullptr)
			tlsReady = true;
		if (getenv("TLS_TEST_VERBOSE"))
			fprintf(stderr, "  [log] %s\n", line);
	});
	ps5::tls::addCertificateFile(ca);
	ps5::tls::setUserAgent("PSFlyCast-test/1");

	for (const std::string& base : { tls, tls12, plain })
	{
		const std::string on = base == tls ? " (TLS 1.3)" : base == tls12 ? " (TLS 1.2)" : " (plain)";
		ok("200 with Content-Length" + on, ask(base + "/ok"), "hello ua=PSFlyCast-test/1");
		std::string chunks = "chunk-one,chunk-two," + std::string(20000, 'x') + std::string(40000, 'y');
		ok("chunked" + on, ask(base + "/chunked"), chunks);
		ok("chunk with an extension, then trailers" + on, ask(base + "/chunk-ext"), "hello world");
		ok("body ended by the close" + on, ask(base + "/close"), "until the close, " + std::string(50000, 'z'));
	}
	expect(tlsReady, "the log says mbedTLS is ready with the one certificate given");

	// Broken answers fail, with nothing given as a body.
	refused("bad chunk size", ask(tls + "/bad-chunk"), "chunk's size");
	refused("negative chunk size", ask(tls + "/bad-chunk-sign"), "chunk's size");
	// A reset: for a caller that checks the body is whole (resetEnds), the end of an answer that
	// runs to the close once some of it came; an error with a length, with chunks, or before any
	// of the body. For any other caller (Flycast's http::get), an error: it would keep it cut short.
	ok("connection reset ends a close-delimited body", ask(tls + "/reset", "GET", "", false, {}, true), "partial");
	ok("connection reset ends a close-delimited body (plain)", ask(plain + "/reset", "GET", "", false, {}, true), "partial");
	for (const std::string& base : { tls, plain })
	{
		const std::string on = base == tls ? " (TLS)" : " (plain)";
		refused("connection reset of a close-delimited body, not asked to end it" + on, ask(base + "/reset"),
				"broke the connection off");
		for (const bool ends : { false, true })
		{
			const std::string how = on + (ends ? ", resetEnds" : "");
			refused("connection reset within a Content-Length" + how, ask(base + "/reset-length", "GET", "", false, {}, ends),
					"broke the connection off");
			refused("connection reset within chunks" + how, ask(base + "/reset-chunked", "GET", "", false, {}, ends),
					"broke the connection off");
			refused("connection reset before any body" + how, ask(base + "/reset-no-body", "GET", "", false, {}, ends),
					"broke the connection off");
		}
	}
	refused("Content-Length longer than the body", ask(tls + "/short"), "ended early");
	refused("Content-Length not a number", ask(tls + "/bad-length"), "length could not be read");
	refused("Content-Length negative", ask(tls + "/bad-length-neg"), "length could not be read");
	refused("Content-Length with a tail", ask(tls + "/bad-length-tail"), "length could not be read");
	refused("a header line over the cap", ask(tls + "/long-header"), "too long");
	ok("a header line just under the cap", ask(tls + "/near-cap-header"), "ok");
	refused("not an HTTP answer", ask(tls + "/not-http"), "not an HTTP answer");
	refused("a body over 8 MiB", ask(tls + "/huge"), "larger than");

	// 1xx before the answer.
	ok("100 then 103 then 200", ask(tls + "/continue"), "after 1xx");
	{
		const Answer a = ask(tls + "/endless-103");
		refused("endless 103 fails", a, "interim");
		expect(a.seconds < 3, "endless 103 fails within 3 s", std::to_string(a.seconds) + " s");
	}

	// Redirects.
	ok("redirect to ?q (same path)", ask(tls + "/dir/page?q=1"), "q2");
	ok("redirect relative to the folder", ask(tls + "/dir/rel"), "sibling");
	ok("redirect absolute", ask(tls + "/abs"), "hello ua=PSFlyCast-test/1");
	refused("https to plain http refused", ask(tls + "/to-plain"), "plain http");
	ok("a redirect's #fragment is not sent", ask(tls + "/fragment"), "hello ua=PSFlyCast-test/1");
	refused("a redirect with a lone CR in its address", ask(tls + "/control-location"), "control character");
	refused("a redirect with a NUL in its address", ask(plain + "/nul-location"), "control character");
	refused("endless redirects end", ask(tls + "/loop"), "too many redirects");
	{
		const std::vector<std::pair<std::string, std::string>> auth{ { "Authorization", "Bearer secret" } };
		ok("307 POST on the same server keeps the method, the body and the Authorization",
				ask(tls + "/post-307-same", "POST", "a=b", false, auth), "POST a=b auth=yes");
		refused("307 POST to another host refused", ask(tls + "/post-307-other", "POST", "a=b", false, auth),
				"post to another server");
		refused("303 from https to plain http refused", ask(tls + "/post-303-other", "POST", "a=b", false, auth),
				"plain http");
		ok("303 POST (plain) to another host goes on as a GET without the Authorization",
				ask(plain + "/post-303-other", "POST", "a=b", false, auth), "GET  auth=no");
		ok("302 GET (plain) to another host loses the Authorization", ask(plain + "/get-302-other", "GET", "", false, auth),
				"GET  auth=no");
	}

	// A service's reason for a status that is not 2xx.
	{
		const Answer quiet = ask(tls + "/missing");
		expect(quiet.status == 404 && quiet.body.empty(), "404 without anyStatus: no body", show(quiet));
		const Answer told = ask(tls + "/missing", "GET", "", true);
		expect(told.status == 404 && told.body == "{\"Error\":\"not here\"}", "404 with anyStatus: its body", show(told));
	}

	// Certificates.
	refused("a certificate from an untrusted authority", ask(untrusted + "/ok"), "certificate was refused");
	refused("a certificate for another name", ask("https://127.0.0.1:" + std::string(argv[2]) + "/ok"),
			"certificate was refused");
	refused("a name the resolver does not know", ask("https://nowhere.invalid:" + std::string(argv[2]) + "/ok"),
			"could not be looked up");
	refused("not an http(s) address", ask("ftp://localhost/x"), "not an http(s) address");

	// Downloads to a file.
	{
		const std::string big = bigBody();
		for (const char *path : { "/big", "/big-chunked" })
		{
			const std::string file = work + "/download.bin";
			uint64_t seen = 0;
			std::string why;
			const int status = ps5::tls::download(tls + path, file, [&](uint64_t done) {
				seen = done;
				return true;
			}, &why);
			expect(status == 200 && readFile(file) == big && seen == big.size(),
					std::string("download ") + path + " byte for byte", "status " + std::to_string(status) + " " + why);
			remove(file.c_str());
		}
		const std::string file = work + "/missing.bin";
		std::string why;
		const int status = ps5::tls::download(tls + "/missing", file, nullptr, &why);
		expect(status == 404 && !exists(file), "download of a 404 leaves no file", "status " + std::to_string(status));
		const std::string stopped = work + "/stopped.bin";
		const int halted = ps5::tls::download(tls + "/big", stopped, [](uint64_t done) { return done < 100000; }, &why);
		expect(halted == -2 && !exists(stopped), "a download stopped by its progress leaves no file",
				"status " + std::to_string(halted));
		const std::string cut = work + "/cut.bin";
		const int broken = ps5::tls::download(tls + "/short", cut, nullptr, &why);
		expect(broken < 0 && broken != -2 && !exists(cut), "a download cut short leaves no file",
				"status " + std::to_string(broken) + " " + why);
		// A reset of a close-delimited body: its end for a download that asks (the updater checks
		// size and SHA-256), an error with no file for one that does not.
		const std::string reset = work + "/reset.bin";
		const int ended = ps5::tls::download(tls + "/reset", reset, nullptr, &why, true);
		expect(ended == 200 && readFile(reset) == "partial", "a download reset after its body, resetEnds: what came",
				"status " + std::to_string(ended) + " " + why);
		remove(reset.c_str());
		const int notEnded = ps5::tls::download(tls + "/reset", reset, nullptr, &why);
		expect(notEnded < 0 && !exists(reset), "a download reset after its body, not asked to end it: no file",
				"status " + std::to_string(notEnded) + " " + why);
	}

	if (failed != 0)
	{
		fprintf(stderr, "tls: %d of %d checks FAILED\n", failed, checks);
		return 1;
	}
	printf("tls: %d checks passed\n", checks);
	return 0;
}
